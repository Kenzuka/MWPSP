#include "mwsound/soundmanagerimp.hpp"

#include "components/debug/log.hpp"
#include "components/files/datapath.hpp"
#include "mwbase/session.hpp"
#include "mwbase/sessionhelpers.hpp"
#include "mwphysics/physicssystem.hpp"
#include "platform/audio_psp.hpp"
#include "platform/cardfile.hpp"
#include "platform/console.hpp"
#include "platform/memstat.hpp"
#include "platform/time.hpp"

#include <pspiofilemgr.h>
#include <pspthreadman.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cctype>
#include <cstdlib>
#include <functional>
#include <unordered_map>
#include <vector>

namespace
{
constexpr int kVoiceCount = 23;
struct SoundHeader { char magic[4]; std::uint32_t rate, samples; };
struct CachedSound
{
	std::vector<std::int16_t> pcm;
	std::uint32_t rate = 0;
	std::uint64_t lastUse = 0;
};

bool s_enabled = false;
std::string s_dataDir;
std::unordered_map<std::string, CachedSound> s_cache;
// (a sound that cannot be cached is refused once, not every frame it is asked for: the sea's ambience is 245 KB and
// a limit smaller than it filled the log at every frame, the persistent log's 64 KiB gone in half a minute)
std::unordered_map<std::string, char> s_refused;
struct ChannelState { std::string file; float volume = 0.0f; float pan = 0.0f; };
std::array<ChannelState, kVoiceCount> s_channels;
std::unordered_map<std::string, int> s_started;
std::unordered_map<std::string, float> s_startVolume;
std::uint32_t s_cacheBytes = 0;
int s_denied = 0;
// Long looping ambient sounds (boat waves, water loops, etc.) stream through the audio driver's loop rings instead of
// occupying the cached PCM budget; the game thread opens/validates the SND1 descriptor, the reader thread reads it.
struct LoopStreamState
{
	std::string path;
	SceUID fd = -1;       // host0: verification packages keep the game-thread descriptor: PPSSPP threads cannot chdir host0
	std::uint32_t rate = 0, samples = 0, left = 0, pos = 0, generation = 0;
	bool active = false;
	float volume = 0.0f, pan = 0.0f;
};
LoopStreamState s_loopStream[PSP_AUDIO_LOOP_SLOTS];
PlatformMutex s_loopStreamLock("MWPSP loop streams");
std::int16_t s_loopScratch[PSP_AUDIO_STREAM_BLOCK_SAMPLES];
constexpr std::uint32_t kLoopStreamThresholdBytes = 128u * 1024u;
float s_fxScale = 1.0f;
float s_musicScale = 1.0f;
constexpr float kOutputGain = 1.4f;
float s_musicVolume = 0.0f;
float s_musicMix = 0.0f;
std::uint32_t s_musicRate = 0;
// The music reader has its own thread: a Memory Stick read of one block costs tens of milliseconds, and the game thread
// cannot afford even one of those inside a frame (measured before this: `sound stream 637 ms (read 637.07)` in a single
// second, all of it in Session::update). The game thread now only posts a playlist; the reader opens, reads and hands
// blocks to the mixer's ring (platform/audio_psp.cpp), which never waits for either of them.
std::vector<std::string> s_playlist;      // the reader's own: the last request it took
std::size_t s_track = 0;
bool s_musicLoop = true;
float s_musicVolumeRequested = 0.0f;
// The reader thread cannot open files: on the PSP a fresh thread has no working directory, and PPSSPP refuses every
// path it is given there (SCE_KERNEL_ERROR_NOCWD), absolute or not. The game thread therefore opens a track and the
// reader only reads that descriptor. Requests and replies pass under s_musicOpenLock; the game thread never waits for
// the reader.
SceUID s_musicFd = -1;
std::uint32_t s_musicLeft = 0;
enum MusicOpenState { kMusicOpenIdle = 0, kMusicOpenRequested = 1, kMusicOpenReady = 2, kMusicOpenFailed = 3 };
PlatformMutex s_musicOpenLock("MWPSP music open");
volatile int s_musicOpenState = kMusicOpenIdle;
std::string s_musicOpenName;
SceUID s_musicOpenFd = -1;
std::uint32_t s_musicOpenRate = 0, s_musicOpenSamples = 0;
std::uint32_t s_musicPending = 0;
std::uint32_t s_musicPendingAt = 0;
// (a Memory Stick read costs more than the bytes: read several blocks at a time, and hand them to the mixer block by block)
constexpr std::uint32_t kMusicReadSamples = PSP_AUDIO_STREAM_BLOCK_SAMPLES * 4;
std::int16_t s_musicScratch[kMusicReadSamples];

// The request the game thread posts (a few strings and a counter: never the file, never a read)
PlatformMutex s_musicPostLock("MWPSP music post");
std::vector<std::string> s_postedPlaylist;
bool s_postedLoop = true;
float s_postedVolume = 0.0f;
unsigned int s_postedGeneration = 1;
unsigned int s_takenGeneration = 0;
volatile bool s_musicThreadRun = false;
SceUID s_musicThread = -1;
// The reader stack is 32 KiB for the track-wrap open path (the earlier 16 KiB assumption was disproved: the real
// crossfade bug was the loop gate below requiring an open fd while the last blocks still drained from pending).
constexpr int kMusicThreadStack = 0x8000;

bool safeSoundName(const std::string& file);

void closeMusicFile()
{
	if (s_musicFd >= 0)
		sceIoClose(s_musicFd);
	s_musicFd = -1;
	s_musicLeft = 0;
}

// The reader's half of the handshake: ask the game thread for a descriptor and wait for its reply.
bool requestMusicOpen(const std::string& name)
{
	s_musicOpenLock.lock();
	s_musicOpenName = name;
	s_musicOpenState = kMusicOpenRequested;
	s_musicOpenLock.unlock();
	// (long enough to outlast a loading screen's synchronous cell read: 15 s; the game thread services the request on
	// its first update after the load)
	for (int i = 0; i < 15000; ++i)
	{
		s_musicOpenLock.lock();
		const int state = s_musicOpenState;
		SceUID fd = s_musicOpenFd;
		const std::uint32_t rate = s_musicOpenRate, samples = s_musicOpenSamples;
		if (state == kMusicOpenReady || state == kMusicOpenFailed)
		{
			s_musicOpenState = kMusicOpenIdle;
			s_musicOpenFd = -1;
		}
		s_musicOpenLock.unlock();
		if (state == kMusicOpenReady)
		{
			if (s_musicRate && rate != s_musicRate)
			{
				sceIoClose(fd);
				logf("audio: incompatible PSP music %s", name.c_str());
				return false;
			}
			s_musicRate = rate;
			s_musicFd = fd;
			s_musicLeft = samples;
			logf("audio: music %s %u Hz, %u samples", name.c_str(), (unsigned)rate, (unsigned)samples);
			return true;
		}
		if (state == kMusicOpenFailed)
			return false;
		sceKernelDelayThread(1000);
	}
	// (the game thread never serviced it: drop the request and let the playlist advance)
	s_musicOpenLock.lock();
	if (s_musicOpenState == kMusicOpenRequested)
		s_musicOpenState = kMusicOpenIdle;
	s_musicOpenLock.unlock();
	logf("audio: music open timed out for %s", name.c_str());
	return false;
}

bool openNextTrack()
{
	std::size_t attempts = 0;
	while (attempts < s_playlist.size())
	{
		if (s_track >= s_playlist.size())
		{
			if (!s_musicLoop)
			{
				pspAudioStreamFinish();
				return false;
			}
			s_track = 0;
		}
		const std::string name = s_playlist[s_track++];
		++attempts;
		if (!safeSoundName(name))
		{
			logf("audio: rejected unsafe music filename");
			continue;
		}
		if (!requestMusicOpen(name))
			continue;
		return true;
	}
	pspAudioStreamFinish();
	return false;
}

bool pumpMusic()
{
	if (!s_musicPending)
	{
		while (s_musicFd < 0)
			if (!openNextTrack())
				return false;
		const std::uint32_t count = std::min<std::uint32_t>(kMusicReadSamples, s_musicLeft);
		const u64 readAt = profTick();
		// (a descriptor read: the reader thread has no path lookup, but an open descriptor reads normally)
		const int bytes = s_musicFd >= 0
			? static_cast<int>(sceIoRead(s_musicFd, s_musicScratch,
				static_cast<SceSize>(count * sizeof(std::int16_t)))) : -1;
		s_musicPending = bytes > 0 ? static_cast<std::uint32_t>(bytes / static_cast<int>(sizeof(std::int16_t))) : 0;
		profAddPart(PROF_SOUND_READ, readAt);
		s_musicLeft -= s_musicPending;
		s_musicPendingAt = 0;
		if (s_musicPending < count)
		{
			logf("audio: short read in music stream");
			closeMusicFile();
		}
		else if (!s_musicLeft)
			closeMusicFile();
		if (!s_musicPending)
			return s_musicFd >= 0 ? true : openNextTrack();
	}
	// (the ring holds a few blocks; hand it what room it has, and keep the rest for the next frames)
	const std::uint32_t block = std::min<std::uint32_t>(PSP_AUDIO_STREAM_BLOCK_SAMPLES, s_musicPending);
	const u64 submitAt = profTick();
	const bool submitted = pspAudioStreamSubmit(s_musicScratch + s_musicPendingAt, block);
	profAddPart(PROF_SOUND_SUBMIT, submitAt);
	if (!submitted)
		return false;
	s_musicPendingAt += block;
	s_musicPending -= block;
	return true;
}

// The game thread posts a playlist here; the reader takes it between reads
void musicTakeRequest()
{
	s_musicPostLock.lock();
	const unsigned int generation = s_postedGeneration;
	const bool fresh = generation != s_takenGeneration;
	if (fresh)
	{
		s_takenGeneration = generation;
		s_playlist = s_postedPlaylist;
		s_musicLoop = s_postedLoop;
		s_musicVolumeRequested = s_postedVolume;
	}
	s_musicPostLock.unlock();
	if (!fresh)
		return;
	closeMusicFile();
	pspAudioStreamStop();
	s_track = 0;
	s_musicPending = 0;
	s_musicPendingAt = 0;
	s_musicRate = 0;
	if (s_playlist.empty())
		return;
	if (!openNextTrack())
		return;
	if (!pspAudioStreamBegin(s_musicRate, s_musicVolumeRequested))
	{
		closeMusicFile();
		logf("audio: PSP music stream initialization failed");
	}
}

void retireLoopStream(int slot)
{
	if (slot < 0 || slot >= PSP_AUDIO_LOOP_SLOTS)
		return;
	s_loopStreamLock.lock();
	LoopStreamState& loop = s_loopStream[slot];
	if (loop.fd >= 0)
		sceIoClose(loop.fd);
	loop.fd = -1;
	loop.path.clear();
	loop.active = false;
	++loop.generation;
	loop.left = 0;
	loop.pos = 0;
	s_loopStreamLock.unlock();
	pspAudioLoopStreamStop(slot);
}

void pumpLoopStreams()
{
	for (int slot = 0; slot < PSP_AUDIO_LOOP_SLOTS; ++slot)
	{
		s_loopStreamLock.lock();
		LoopStreamState& state = s_loopStream[slot];
		const std::string path = state.path;
		const SceUID fd = state.fd;
		const std::uint32_t generation = state.generation;
		const bool active = state.active;
		std::uint32_t left = state.left, pos = state.pos;
		const std::uint32_t samples = state.samples;
		s_loopStreamLock.unlock();
		if (!active || path.empty())
			continue;
		if (left == 0)
		{
			s_loopStreamLock.lock();
			if (state.path == path && state.generation == generation && state.active)
			{
				state.pos = 0;
				state.left = samples;
			}
			s_loopStreamLock.unlock();
			continue;
		}
		// Refill a full ring block at a time (one Memory Stick seek/read per block instead of a few hundred small ones).
		const std::uint32_t freeSamples = pspAudioLoopStreamFree(slot);
		if (freeSamples < PSP_AUDIO_STREAM_BLOCK_SAMPLES)
			continue;
		const std::uint32_t chunk = std::min<std::uint32_t>(PSP_AUDIO_STREAM_BLOCK_SAMPLES, left);
		const std::uint64_t offset = static_cast<std::uint64_t>(sizeof(SoundHeader)) + static_cast<std::uint64_t>(pos) * 2ULL;
		if (fd >= 0)
		{
			s_loopStreamLock.lock();
			const bool same = state.fd == fd && state.generation == generation && state.active;
			bool readOk = false;
			if (same && sceIoLseek(fd, static_cast<SceOff>(offset), PSP_SEEK_SET) == static_cast<SceOff>(offset))
			{
				const int bytes = static_cast<int>(sceIoRead(fd, s_loopScratch,
					static_cast<SceSize>(chunk * sizeof(std::int16_t))));
				readOk = bytes == static_cast<int>(chunk * sizeof(std::int16_t));
			}
			if (same)
			{
				if (readOk)
				{
					state.pos = pos + chunk;
					state.left = left > chunk ? left - chunk : 0;
				}
				else
				{
					state.pos = 0;
					state.left = samples;
				}
			}
			s_loopStreamLock.unlock();
			if (same && readOk)
				pspAudioLoopStreamSubmit(slot, s_loopScratch, chunk);
			continue;
		}
		if (!cardFileReadAt(path.c_str(), offset, s_loopScratch, static_cast<std::size_t>(chunk) * sizeof(std::int16_t)))
		{
			s_loopStreamLock.lock();
			if (state.path == path && state.generation == generation && state.active)
			{
				state.pos = 0;
				state.left = samples;
			}
			s_loopStreamLock.unlock();
			continue;
		}
		s_loopStreamLock.lock();
		const bool same = state.path == path && state.generation == generation && state.active;
		if (same)
		{
			state.pos = pos + chunk;
			state.left = left > chunk ? left - chunk : 0;
		}
		s_loopStreamLock.unlock();
		if (same)
			pspAudioLoopStreamSubmit(slot, s_loopScratch, chunk);
	}
}

int musicThread(SceSize, void*)
{
	// New PSP threads (and PPSSPP's emulated ones) start without an I/O current directory: absolute paths passed to
	// sceIoOpen from a fresh thread fail with SCE_KERNEL_ERROR_NOCWD. Set the package device root before the loop
	// reader reopens its cached card handle on this thread.
	const bool host = s_dataDir.compare(0, 6, "host0:") == 0;
	if (sceIoChdir(host ? "host0:/" : "ms0:/") < 0)
		sceIoChdir("/");
	while (s_musicThreadRun)
	{
		musicTakeRequest();
		pumpLoopStreams();
		// Hand the ring block after block while it has room; sleep when it is full or there is nothing to play.
		// Do not require an open fd here: at a track's end closeMusicFile() clears it while the last pending blocks
		// still need submitting, and pumpMusic() opens the next track once pending reaches zero. Gating on fd left the
		// reader asleep forever with pending=8512, fd=-1 after the first track (the hardware underrun regression).
		if (pumpMusic())
			continue;
		sceKernelDelayThread(4000);
	}
	return 0;
}

void stopMusicThread()
{
	if (s_musicThread < 0)
		return;
	s_musicThreadRun = false;
	sceKernelWaitThreadEnd(s_musicThread, nullptr);
	sceKernelDeleteThread(s_musicThread);
	s_musicThread = -1;
}

bool safeSoundName(const std::string& file)
{
	if (file.empty() || file.find("..") != std::string::npos || file.find('/') != std::string::npos
		|| file.find('\\') != std::string::npos || file.find(':') != std::string::npos)
		return false;
	for (unsigned char ch : file)
		if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')
			|| ch == '_' || ch == '-' || ch == '.'))
			return false;
	return file.size() > 4 && file.compare(file.size() - 4, 4, ".snd") == 0;
}

static void soundRange(const GameData& game, const SoundDef& def, float& minDist, float& maxDist)
{
	float lo = static_cast<float>(def.minRange), hi = static_cast<float>(def.maxRange);
	if (def.minRange == 0 && def.maxRange == 0)
	{
		lo = game.gmstf("faudiodefaultmindistance", 5.0f);
		hi = game.gmstf("faudiodefaultmaxdistance", 40.0f);
	}
	minDist = std::max(1.0f, lo * game.gmstf("faudiomindistancemult", 20.0f));
	maxDist = std::max(minDist, hi * game.gmstf("faudiomaxdistancemult", 50.0f));
}

bool voiceUses(const std::string& file)
{
	for (int i = 0; i < kVoiceCount; ++i)
		if (s_channels[i].file == file && pspAudioVoicePlaying(i))
			return true;
	return false;
}

void evict(std::uint32_t incoming)
{
	while (s_cacheBytes + incoming > g_profile.soundCacheBytes)
	{
		auto oldest = s_cache.end();
		for (auto it = s_cache.begin(); it != s_cache.end(); ++it)
			if (!voiceUses(it->first) && (oldest == s_cache.end() || it->second.lastUse < oldest->second.lastUse))
				oldest = it;
		if (oldest == s_cache.end())
			return;
		s_cacheBytes -= static_cast<std::uint32_t>(oldest->second.pcm.size() * sizeof(std::int16_t));
		s_cache.erase(oldest);
	}
}

CachedSound* load(const std::string& file)
{
	if (!safeSoundName(file))
	{
		logf("audio: rejected unsafe sound name");
		return nullptr;
	}
	auto found = s_cache.find(file);
	if (found != s_cache.end())
	{
		found->second.lastUse = platformMonotonicMilliseconds();
		return &found->second;
	}
	if (s_refused.count(file))
		return nullptr;
	const std::string path = shardedPath(s_dataDir, "snd", file);
	FILE* input = std::fopen(path.c_str(), "rb");
	if (!input)
	{
		logf("audio: missing %s", file.c_str());
		return nullptr;
	}
	SoundHeader header{};
	if (std::fread(&header, sizeof(header), 1, input) != 1 || std::memcmp(header.magic, "SND1", 4) != 0
		|| !header.rate || !header.samples || header.samples > (1u << 25))
	{
		std::fclose(input);
		logf("audio: invalid or non-PCM PSP sound %s", file.c_str());
		return nullptr;
	}
	const std::uint32_t bytes = header.samples * sizeof(std::int16_t);
	evict(bytes);
	if (s_cacheBytes + bytes > g_profile.soundCacheBytes)
	{
		std::fclose(input);
		logf("audio: cache limit prevents loading %s (%lu bytes)", file.c_str(), static_cast<unsigned long>(bytes));
		s_refused[file] = 1;
		return nullptr;
	}
	CachedSound sound;
	sound.rate = header.rate;
	try
	{
		if (!tryResize(sound.pcm, header.samples))
		{
			std::fclose(input);
			logf("audio: memory probe failed for %s (%lu samples)", file.c_str(),
				static_cast<unsigned long>(header.samples));
			return nullptr;
		}
	}
	catch (...)
	{
		std::fclose(input);
		logf("audio: allocation failed for %s (%lu samples)", file.c_str(),
			static_cast<unsigned long>(header.samples));
		return nullptr;
	}
	const bool samplesRead = std::fread(sound.pcm.data(), sizeof(std::int16_t), header.samples, input) == header.samples;
	const bool noTrailingBytes = std::fgetc(input) == EOF && !std::ferror(input);
	std::fclose(input);
	if (!samplesRead || !noTrailingBytes)
	{
		logf("audio: truncated or trailing PCM data in %s", file.c_str());
		return nullptr;
	}
	sound.lastUse = platformMonotonicMilliseconds();
	s_cacheBytes += bytes;
	return &s_cache.emplace(file, std::move(sound)).first->second;
}
}

bool audioInit(const char* dataDir)
{
	if (!dataDir || !*dataDir)
		return false;
	s_dataDir = dataDir;
	s_enabled = pspAudioDriverInit();
	logf(s_enabled ? "audio: PSP PCM output ready" : "audio: PSP output initialization failed");
	return s_enabled;
}

unsigned audioCacheBytes() { return s_cacheBytes; }
bool audioEnabled() { return s_enabled; }
int audioStartedCount(const std::string& file)
{
	auto it = s_started.find(file);
	return it == s_started.end() ? 0 : it->second;
}
float audioStartVolume(const std::string& file)
{
	auto it = s_startVolume.find(file);
	return it == s_startVolume.end() ? -1.0f : it->second;
}
int audioDeniedCount() { return s_denied; }

void audioCacheClear()
{
	// (the reader owns the file: an empty request stops it, and it closes what it had)
	s_musicPostLock.lock();
	s_postedPlaylist.clear();
	++s_postedGeneration;
	s_musicPostLock.unlock();
	s_musicPending = 0;
	s_musicPendingAt = 0;
	s_musicRate = 0;
	for (int i = 0; i < kVoiceCount; ++i)
	{
		if (s_enabled)
			pspAudioVoiceStop(i);
		s_channels[i] = ChannelState{};
	}
	for (int slot = 0; slot < PSP_AUDIO_LOOP_SLOTS; ++slot)
		retireLoopStream(slot);
	s_cache.clear();
	s_cacheBytes = 0;
}

void audioCacheTrim()
{
	// (the music stream does not use the cache; a voice still playing keeps its sound)
	for (auto it = s_cache.begin(); it != s_cache.end();)
	{
		if (voiceUses(it->first))
		{
			++it;
			continue;
		}
		s_cacheBytes -= static_cast<std::uint32_t>(it->second.pcm.size() * sizeof(std::int16_t));
		it = s_cache.erase(it);
	}
}

void audioExit()
{
	stopMusicThread();
	for (int slot = 0; slot < PSP_AUDIO_LOOP_SLOTS; ++slot)
		retireLoopStream(slot);
	audioCacheClear();
	pspAudioDriverExit();
	s_enabled = false;
	s_dataDir.clear();
}

void audioPreload(const std::string& file)
{
	if (s_enabled && !file.empty())
		load(file);
}

float audioDuration(const std::string& file)
{
	if (!safeSoundName(file))
		return 0.0f;
	auto found = s_cache.find(file);
	if (found != s_cache.end())
		return found->second.rate ? static_cast<float>(found->second.pcm.size()) / found->second.rate : 0.0f;
	const std::string path = shardedPath(s_dataDir, "snd", file);
	FILE* input = std::fopen(path.c_str(), "rb");
	if (!input)
		return 0.0f;
	SoundHeader header{};
	const bool ok = std::fread(&header, sizeof(header), 1, input) == 1 && std::memcmp(header.magic, "SND1", 4) == 0
		&& header.rate && header.samples;
	std::fclose(input);
	return ok ? static_cast<float>(header.samples) / header.rate : 0.0f;
}

void audioMusicPlay(const std::vector<std::string>& files, float volume, bool loop)
{
	s_musicVolume = std::max(0.0f, volume);
	s_musicMix = s_musicVolume * s_musicScale * kOutputGain;
	s_musicRate = 0;
	if (!s_enabled)
		return;
	// (the reader opens, reads and starts the stream: a Memory Stick read in this call would stall the frame that asked
	// for the track)
	s_musicPostLock.lock();
	s_postedPlaylist = files;
	s_postedLoop = loop;
	s_postedVolume = s_musicMix;
	++s_postedGeneration;
	s_musicPostLock.unlock();
}

float audioMusicMix()
{
	return s_musicMix;
}

// The game thread's half of the handshake: open the descriptor the reader asked for, validate the SND1 header and
// size (path lookup works here), and hand it over. Never blocks on the reader.
void serviceMusicOpen()
{
	std::string name;
	s_musicOpenLock.lock();
	if (s_musicOpenState != kMusicOpenRequested)
	{
		s_musicOpenLock.unlock();
		return;
	}
	name = s_musicOpenName;
	s_musicOpenLock.unlock();

	const std::string path = s_dataDir + "/music/" + name;
	SceUID fd = sceIoOpen(path.c_str(), PSP_O_RDONLY, 0);
	if (fd < 0)
	{
		// The data file cache may hold the open-file table's remaining slots: release them and retry once.
		cardFilesCloseAll();
		fd = sceIoOpen(path.c_str(), PSP_O_RDONLY, 0);
	}
	std::uint32_t rate = 0, samples = 0;
	if (fd < 0)
		logf("audio: music open failed for %s (0x%08x)", name.c_str(), (unsigned)fd);
	else
	{
		SoundHeader header{};
		const int got = static_cast<int>(sceIoRead(fd, &header, sizeof(header)));
		if (got != static_cast<int>(sizeof(header)) || std::memcmp(header.magic, "SND1", 4) != 0
			|| !header.rate || header.rate > 48000 || !header.samples || header.samples > (1u << 28))
		{
			logf("audio: invalid PSP music %s", name.c_str());
			sceIoClose(fd);
			fd = -1;
		}
		else
		{
			const SceOff size = sceIoLseek(fd, 0, PSP_SEEK_END);
			if (size != static_cast<SceOff>(12ULL + static_cast<unsigned long long>(header.samples) * 2ULL)
				|| sceIoLseek(fd, static_cast<SceOff>(sizeof(header)), PSP_SEEK_SET) < 0)
			{
				logf("audio: invalid length for music %s", name.c_str());
				sceIoClose(fd);
				fd = -1;
			}
			else
			{
				rate = header.rate;
				samples = header.samples;
			}
		}
	}
	s_musicOpenLock.lock();
	if (s_musicOpenState == kMusicOpenRequested && s_musicOpenName == name)
	{
		s_musicOpenFd = fd;
		s_musicOpenRate = rate;
		s_musicOpenSamples = samples;
		s_musicOpenState = fd >= 0 ? kMusicOpenReady : kMusicOpenFailed;
	}
	else if (fd >= 0)
		sceIoClose(fd);      // (a newer request replaced this one while the header was read)
	s_musicOpenLock.unlock();
}

void audioUpdate()
{
	if (!s_enabled)
		return;
	serviceMusicOpen();
	{
		static std::uint32_t loggedUnderruns = 0;
		const std::uint32_t underruns = pspAudioStreamUnderruns();
		if (underruns < loggedUnderruns)
			loggedUnderruns = underruns;
		else if (underruns >= loggedUnderruns + 200)
		{
			loggedUnderruns = underruns;
			logf("audio: music stream starved underruns=%u fd=%d left=%u pending=%u state=%d",
				(unsigned)underruns, (int)s_musicFd, (unsigned)s_musicLeft, (unsigned)s_musicPending,
				(int)s_musicOpenState);
		}
	}
	if (s_musicThread >= 0)
	{
		SceKernelThreadInfo info;
		memset(&info, 0, sizeof(info));
		info.size = sizeof(info);
		if (sceKernelReferThreadStatus(s_musicThread, &info) < 0
			|| (info.status != PSP_THREAD_STOPPED && info.status != PSP_THREAD_KILLED))
			return;
		logf("audio: music reader stopped (status %d exit 0x%08x); restarting", info.status, (unsigned)info.exitStatus);
		sceKernelDeleteThread(s_musicThread);
		s_musicThread = -1;
		s_musicThreadRun = false;
		// Drop the stale stream and force the restarted reader to take the posted playlist again.
		closeMusicFile();
		s_musicPending = 0;
		s_musicPendingAt = 0;
		s_musicRate = 0;
		pspAudioStreamStop();
		s_takenGeneration = 0;
	}
	s_musicThreadRun = true;
	s_musicThread = sceKernelCreateThread("MWPSP music", musicThread, 0x18, kMusicThreadStack, 0, nullptr);
	if (s_musicThread < 0 || sceKernelStartThread(s_musicThread, 0, nullptr) < 0)
	{
		if (s_musicThread >= 0)
			sceKernelDeleteThread(s_musicThread);
		s_musicThread = -1;
		s_musicThreadRun = false;
		logf("audio: the music reader thread did not start; music stays off");
	}
}

bool startLoopStream(const std::string& file, float volume, float pan, int& channel)
{
	if (!safeSoundName(file) || !(volume > 0.0f))
		return false;
	const std::string path = shardedPath(s_dataDir, "snd", file);
	const SceUID fd = sceIoOpen(path.c_str(), PSP_O_RDONLY, 0);
	if (fd < 0)
		return false;
	SoundHeader header{};
	const int got = static_cast<int>(sceIoRead(fd, &header, sizeof(header)));
	const SceOff size = sceIoLseek(fd, 0, PSP_SEEK_END);
	const bool usable = got == static_cast<int>(sizeof(header)) && std::memcmp(header.magic, "SND1", 4) == 0
		&& header.rate && header.rate <= 48000 && header.samples && header.samples <= (1u << 27)
		&& size == static_cast<SceOff>(sizeof(header) + static_cast<unsigned long long>(header.samples) * 2ULL)
		&& static_cast<unsigned long long>(header.samples) * 2ULL >= kLoopStreamThresholdBytes;
	const bool host = path.compare(0, 6, "host0:") == 0;
	if (!usable || !host)
		sceIoClose(fd);
	int slot = -1;
	if (usable)
	{
		s_loopStreamLock.lock();
		for (int i = 0; i < PSP_AUDIO_LOOP_SLOTS; ++i)
			if (s_loopStream[i].path.empty() && !s_loopStream[i].active)
			{
				slot = i;
				break;
			}
		if (slot >= 0)
		{
			LoopStreamState& state = s_loopStream[slot];
			state.path = path;
			state.fd = host ? fd : -1;
			state.rate = header.rate;
			state.samples = header.samples;
			state.left = header.samples;
			state.pos = 0;
			++state.generation;
			state.active = true;
			state.volume = volume;
			state.pan = pan;
		}
		s_loopStreamLock.unlock();
	}
	if (!usable || slot < 0)
	{
		if (host)
			sceIoClose(fd);
		return false;
	}
	if (!pspAudioLoopStreamBegin(slot, header.rate, volume * s_fxScale, pan))
	{
		retireLoopStream(slot);
		return false;
	}
	channel = kVoiceCount + slot;
	++s_started[file];
	s_startVolume[file] = volume;
	logf("audio: streaming loop %s %u Hz, %u samples (slot %d)", file.c_str(), (unsigned)header.rate,
		(unsigned)header.samples, slot);
	return true;
}

int audioPlay(const std::string& file, float volume, float pan, bool loop, float pitch)
{
	if (!s_enabled || file.empty())
		return -1;
	if (loop && pitch > 0.99f && pitch < 1.01f)
	{
		int channel = -1;
		if (startLoopStream(file, volume, pan, channel))
			return channel;
	}
	CachedSound* sound = load(file);
	if (!sound)
		return -1;
	const int voice = pspAudioVoiceStart(sound->pcm.data(), static_cast<std::uint32_t>(sound->pcm.size()),
		sound->rate, volume * s_fxScale, pan, loop, pitch);
	if (voice < 0)
	{
		++s_denied;
		return -1;
	}
	s_channels[voice].file = file;
	s_channels[voice].volume = volume;
	s_channels[voice].pan = pan;
	++s_started[file];
	s_startVolume[file] = volume;
	return voice;
}

bool audioPlaying(int voice)
{
	if (!s_enabled)
		return false;
	if (voice >= kVoiceCount && voice < kVoiceCount + PSP_AUDIO_LOOP_SLOTS)
		return pspAudioLoopStreamActive(voice - kVoiceCount);
	return pspAudioVoicePlaying(voice);
}

float audioLoudness(int voice)
{
	if (!audioPlaying(voice))
		return 0.0f;
	if (voice >= kVoiceCount)
		return 0.5f;
	if (voice < 0)
		return 0.0f;
	auto found = s_cache.find(s_channels[voice].file);
	if (found == s_cache.end())
		return 0.0f;
	const auto& pcm = found->second.pcm;
	const std::uint32_t pos = pspAudioVoicePosition(voice);
	const std::uint32_t end = std::min<std::uint32_t>(static_cast<std::uint32_t>(pcm.size()), pos + 512);
	if (pos >= end)
		return 0.0f;
	float sum = 0.0f;
	for (std::uint32_t i = pos; i < end; i += 2)
	{
		const float sample = pcm[i] * (1.0f / 32768.0f);
		sum += sample * sample;
	}
	return std::sqrt(sum / ((end - pos + 1) / 2));
}

void audioStop(int voice)
{
	if (voice >= kVoiceCount && voice < kVoiceCount + PSP_AUDIO_LOOP_SLOTS)
	{
		retireLoopStream(voice - kVoiceCount);
		return;
	}
	if (s_enabled)
		pspAudioVoiceStop(voice);
	if (voice >= 0 && voice < kVoiceCount)
		s_channels[voice] = ChannelState{};
}

void audioSetMix(int voice, float volume, float pan)
{
	if (voice >= kVoiceCount && voice < kVoiceCount + PSP_AUDIO_LOOP_SLOTS)
	{
		const int slot = voice - kVoiceCount;
		s_loopStreamLock.lock();
		LoopStreamState& state = s_loopStream[slot];
		state.volume = volume;
		state.pan = pan;
		const bool active = state.active;
		s_loopStreamLock.unlock();
		if (active && s_enabled)
			pspAudioLoopStreamSetMix(slot, volume * s_fxScale, pan);
		return;
	}
	if (s_enabled)
		pspAudioVoiceSetMix(voice, volume * s_fxScale, pan);
	if (voice >= 0 && voice < kVoiceCount)
	{
		s_channels[voice].volume = volume;
		s_channels[voice].pan = pan;
	}
}

void audioSetScales(float effects, float music)
{
	s_fxScale = std::max(0.0f, effects);
	s_musicScale = std::max(0.0f, music);
	s_musicMix = s_musicVolume * s_musicScale * kOutputGain;
	if (s_enabled)
		pspAudioStreamSetVolume(s_musicMix);
	for (int i = 0; i < kVoiceCount; ++i)
		if (pspAudioVoicePlaying(i))
			pspAudioVoiceSetMix(i, s_channels[i].volume * s_fxScale, s_channels[i].pan);
	s_loopStreamLock.lock();
	for (int slot = 0; slot < PSP_AUDIO_LOOP_SLOTS; ++slot)
		if (s_loopStream[slot].active)
			pspAudioLoopStreamSetMix(slot, s_loopStream[slot].volume * s_fxScale, s_loopStream[slot].pan);
	s_loopStreamLock.unlock();
}

void Session::mix3d(const float* pos, float& volume, float& pan, float minDist, float maxDist, bool inverse,
	float cullDist)
{
	const float dx = pos[0] - listener[0], dy = pos[1] - listener[1], dz = pos[2] - listener[2];
	const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
	const float attenuation = inverse ? (dist <= minDist ? 1.0f : minDist / std::min(dist, maxDist))
		: dist <= minDist ? 1.0f : std::max(0.0f, 1.0f - (dist - minDist) / std::max(1.0f, maxDist - minDist));
	volume *= cullDist > 0.0f && dist > cullDist ? 0.0f : attenuation;
	const float relative = std::atan2(dx, dy) - listener[3];
	pan = dist > 1.0f ? std::sin(relative) * 0.8f : 0.0f;
}

void Session::playSound(int ref, const std::string& soundId, float volume, float pitch, bool script)
{
	auto found = w.game.sounds.find(lower(soundId));
	if (found == w.game.sounds.end())
		return;
	volume *= found->second.volume;
	float pan = 0.0f;
	if (ref >= 0 && ref < static_cast<int>(w.refs.size()))
	{
		const float pos[3] = { w.refs[ref].pos[0], w.refs[ref].pos[1], w.refs[ref].pos[2] + 50.0f };
		float minDist, maxDist;
		soundRange(w.game, found->second, minDist, maxDist);
		mix3d(pos, volume, pan, minDist, maxDist, true, maxDist);
	}
	if (volume > 0.01f)
	{
		const int channel = audioPlay(found->second.file, volume, pan, false, pitch);
		if (script && ref >= 0 && channel >= 0 && scriptSounds.size() < 16)
			scriptSounds.push_back({ ref, lower(soundId), w.time + audioDuration(found->second.file) / std::max(pitch, 0.1f) });
	}
}

void Session::preloadSound(const std::string& soundId)
{
	auto found = w.game.sounds.find(lower(soundId));
	if (found != w.game.sounds.end())
		audioPreload(found->second.file);
}

void Session::playRandomSound(int ref, const std::string& prefix, float volume)
{
	std::vector<std::string> ids;
	for (int suffix = 1; suffix <= 9; ++suffix)
		if (w.game.sounds.count(prefix + std::to_string(suffix)))
			ids.push_back(prefix + std::to_string(suffix));
	if (!ids.empty())
		playSound(ref, ids[std::rand() % ids.size()], volume);
}

void Session::loopSound(int ref, const std::string& soundId, bool start, float volume, float pitch)
{
	const std::string id = lower(soundId);
	for (std::size_t i = 0; i < loopSounds.size(); ++i)
		if (loopSounds[i].ref == ref && loopSounds[i].id == id)
		{
			if (!start)
			{
				audioStop(loopSounds[i].channel);
				loopSounds.erase(loopSounds.begin() + i);
			}
			return;
		}
	if (!start || ref < 0 || ref >= static_cast<int>(w.refs.size()) || w.game.sounds.find(id) == w.game.sounds.end())
		return;
	loopSounds.push_back({ ref, id, -1, volume, pitch });
	updateLoopSounds();
}

bool Session::soundPlaying(int ref, const std::string& soundId)
{
	const std::string id = lower(soundId);
	for (const auto& loop : loopSounds)
		if (loop.ref == ref && loop.id == id)
			return true;
	for (std::size_t i = 0; i < scriptSounds.size();)
		if (w.time >= scriptSounds[i].until)
			scriptSounds.erase(scriptSounds.begin() + i);
		else if (scriptSounds[i].ref == ref && scriptSounds[i].id == id)
			return true;
		else
			++i;
	return false;
}

void Session::updateLoopSounds()
{
	dropDeadLoops();
	std::vector<float> volumes(loopSounds.size(), 0.0f), pans(loopSounds.size(), 0.0f), order;
	for (std::size_t i = 0; i < loopSounds.size(); ++i)
	{
		const LoopSound& loop = loopSounds[i];
		auto sound = w.game.sounds.find(loop.id);
		float volume = (sound == w.game.sounds.end() ? 1.0f : sound->second.volume) * loop.volume;
		const float pos[3] = { w.refs[loop.ref].pos[0], w.refs[loop.ref].pos[1], w.refs[loop.ref].pos[2] + 50.0f };
		if (sound != w.game.sounds.end())
		{
			float minDist, maxDist;
			soundRange(w.game, sound->second, minDist, maxDist);
			mix3d(pos, volume, pans[i], minDist, maxDist, true, 2000.0f);
		}
		volumes[i] = volume;
	}
	order = volumes;
	float floorVolume = 0.01f;
	if (order.size() > 12)
	{
		std::sort(order.begin(), order.end(), std::greater<float>());
		floorVolume = std::max(floorVolume, order[11]);
	}
	for (std::size_t i = 0; i < loopSounds.size(); ++i)
	{
		LoopSound& loop = loopSounds[i];
		const bool audible = volumes[i] >= floorVolume && volumes[i] > 0.01f;
		loop.heard = audible;
		if (loop.channel >= 0 && !audioPlaying(loop.channel))
			loop.channel = -1;
		if (!audible)
		{
			audioStop(loop.channel);
			loop.channel = -1;
		}
		else if (loop.channel < 0)
		{
			auto sound = w.game.sounds.find(loop.id);
			if (sound != w.game.sounds.end())
				loop.channel = audioPlay(sound->second.file, volumes[i], pans[i], true, loop.pitch);
		}
		else
			audioSetMix(loop.channel, volumes[i], pans[i]);
	}
}

void Session::stopLoopSounds()
{
	for (const auto& loop : loopSounds)
		audioStop(loop.channel);
	loopSounds.clear();
	scriptSounds.clear();
}

bool Session::sayDone(int ref)
{
	auto found = sayUntil.find(ref);
	return found == sayUntil.end() || w.time >= found->second;
}

void Session::say(int ref, const std::string& file, const std::string& text)
{
	std::string key = lower(file);
	for (char& ch : key)
		if (ch == '/')
			ch = '\\';
	float duration = 0.0f;
	const bool actor = ref >= 0 && ref < static_cast<int>(w.refs.size());
	int& channel = actor ? w.refs[ref].voiceChannel : uiVoiceChannel;
	if (channel >= 0)
	{
		if (audioPlaying(channel))
			audioStop(channel);
		channel = -1;
	}
	std::string voiceFile;
	const bool voiced = w.game.voiceFile(key, &voiceFile);
	if (voiced)
	{
		float volume = 1.0f, pan = 0.0f;
		if (actor)
		{
			const float pos[3] = { w.refs[ref].pos[0], w.refs[ref].pos[1], w.refs[ref].pos[2] + 110.0f };
			mix3d(pos, volume, pan, 300.0f, 2500.0f);
		}
		channel = audioPlay(voiceFile, volume, pan);
		duration = audioDuration(voiceFile);
	}
	else if (!key.empty())
	{
		logf("voice missing: %s", key.c_str());
		monitorOnce(("voice:" + key).c_str(), "missing voice line %s", key.c_str());
	}
	if (duration <= 0.0f)
		duration = 1.0f + static_cast<float>(text.size()) * 0.06f;
	if (actor)
	{
		sayUntil[ref] = w.time + duration;
		w.refs[ref].helloTimer = std::max(w.refs[ref].helloTimer, duration + 20.0f);
	}
	// (a spoken line starts here: the voice file and how long the scripts must wait for it)
	logf("say: ref %d vo %d %s (%.2f s, channel %d, time %.1f until %.1f)", ref, voiced ? 1 : 0,
		voiceFile.empty() ? "-" : voiceFile.c_str(), duration, channel, w.time, w.time + duration);
	if (!text.empty() && (g_subtitles || !voiced))
	{
		subtitle = text;
		subtitleUntil = w.time + duration + 0.5f;
	}
}

void Session::playMusic(bool battle)
{
	std::vector<std::string> files = battle && !w.game.battleMusic.empty() ? w.game.battleMusic : w.game.music;
	if (files.size() > 1)
		std::rotate(files.begin(), files.begin() + std::rand() % files.size(), files.end());
	battleMusic = battle && !w.game.battleMusic.empty();
	audioMusicPlay(files, battleMusic ? 0.35f : 0.3f);
}

void Session::streamMusic(const std::string& file)
{
	std::string normalized = file;
	for (char& ch : normalized)
		ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
	const std::size_t dot = normalized.rfind('.');
	if (dot != std::string::npos && normalized.find('/', dot) == std::string::npos
		&& normalized.find('\\', dot) == std::string::npos)
		normalized.erase(dot);
	for (char& ch : normalized)
		if (!std::isalnum(static_cast<unsigned char>(ch)))
			ch = '_';
	const std::string name = "music_" + normalized + ".snd";
	audioMusicPlay({ name }, 0.3f, false);
}

void Session::updateMusic(float dt)
{
	bool fighting = false;
	for (int i : w.loadedActors)
	{
		const Ref& ref = w.refs[i];
		if (ref.ai == AI_COMBAT && !ref.dead && !ref.ally && w.distanceToPlayer(i) < 3000.0f)
		{
			fighting = true;
			break;
		}
	}
	if (fighting)
	{
		calmFor = 0.0f;
		if (!battleMusic)
			playMusic(true);
	}
	else if (battleMusic && (calmFor += dt) > 5.0f)
		playMusic(false);
}

void Session::updateAmbience()
{
	static const float radius = 1000.0f, outdoorTolerance = 1024.0f, indoorTolerance = 512.0f;
	static const int points = 8;
	if (w.time >= waterNext || w.time < waterNext - 1.0f)
	{
		waterNext = w.time + 0.25f;
		float volume = 0.0f;
		Cell& here = w.here();
		if (w.current >= 0 && here.hasWater())
		{
			const float distance = std::fabs(here.waterZ - w.player.feet[2]);
			const bool interior = w.cells[w.current].interior;
			if (playerEyeZ(w.player) < here.waterZ)
				volume = 1.0f;
			else if (!interior && distance < outdoorTolerance)
			{
				Scene scene = w.scene();
				const float step = radius * 2.0f / (points - 1);
				int under = 0;
				for (int x = 0; x < points; ++x)
					for (int y = 0; y < points; ++y)
					{
						const float px = w.player.feet[0] - radius + x * step;
						const float py = w.player.feet[1] - radius + y * step;
						float floor = -1e9f, got;
						for (Cell* cell : scene.cells)
							if (collisionLandFloor(cell->collision, px, py, 1e6f, -1e6f, &got) && got > floor)
								floor = got;
						under += floor < 0.0f;
					}
				volume = under * 2.0f / (points * points);
			}
			else if (interior && distance < indoorTolerance)
				volume = (indoorTolerance - distance) / indoorTolerance;
		}
		waterVolume = std::min(1.0f, volume);
	}
	auto sound = w.game.sounds.find(lower(w.game.waterSound));
	if (waterVolume <= 0.0f || w.game.waterSound.empty() || sound == w.game.sounds.end())
	{
		if (waterChannel >= 0)
		{
			audioStop(waterChannel);
			waterChannel = -1;
		}
		return;
	}
	const float volume = sound->second.volume * waterVolume;
	if (waterChannel < 0 || !audioPlaying(waterChannel))
		waterChannel = audioPlay(sound->second.file, volume, 0.0f, true);
	else
		audioSetMix(waterChannel, volume, 0.0f);
}

void Session::updateRegionSounds(float dt)
{
	if (w.current >= 0 && w.cells[w.current].underSky() && w.weatherNow <= 3 && (ambientTimer -= dt) <= 0.0f)
	{
		ambientTimer = 1.0f + (std::rand() % 400) / 100.0f;
		auto region = w.game.regions.find(w.cells[w.current].region);
		if (region == w.game.regions.end() || region->second.ambient.empty())
			return;
		int total = 0;
		for (const auto& sound : region->second.ambient)
			total += sound.second;
		int roll = std::rand() % 100;
		if (roll >= total)
			return;
		for (const auto& sound : region->second.ambient)
		{
			if (roll < sound.second)
			{
				playSound(-1, sound.first);
				break;
			}
			roll -= sound.second;
		}
	}
}

void Session::dropDeadLoops()
{
	for (std::size_t i = 0; i < loopSounds.size();)
	{
		LoopSound& loop = loopSounds[i];
		if (loop.ref < 0 || loop.ref >= static_cast<int>(w.refs.size()) || !w.active(loop.ref)
			|| !w.refs[loop.ref].visible())
		{
			audioStop(loop.channel);
			loopSounds.erase(loopSounds.begin() + i);
			continue;
		}
		++i;
	}
}
