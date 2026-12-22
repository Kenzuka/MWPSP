#include "platform/audio_psp.hpp"

#include <algorithm>
#include <cmath>

#include <pspaudio.h>
#include <pspthreadman.h>
#include <psputils.h>

#include "components/debug/log.hpp"

namespace
{
constexpr int kVoiceCount = 23;
constexpr unsigned kOutputFrames = 1024;
constexpr unsigned kOutputRate = 44100;
// Music is handed over through a ring the game thread writes and the mixer reads, so neither waits for the other. It holds
// four of the game's read chunks (a block and a bit under half a second of audio at 44.1 kHz).
constexpr unsigned kStreamCapacity = PSP_AUDIO_STREAM_BLOCK_SAMPLES * 4;
constexpr unsigned kStreamMask = kStreamCapacity - 1;
static_assert((kStreamCapacity & kStreamMask) == 0, "the stream ring's size is a power of two");
// The mixer takes the voices' lock for one chunk at a time: the game thread starts, stops and steers sounds too, and
// waiting for a whole block's mix stalled it for milliseconds every frame.
constexpr unsigned kMixChunk = 128;

// The Allegrex FPU is single-precision only: every `double` on the PSP is a libgcc soft-float call. The mixer used to
// keep the play position and stream phase in doubles, i.e. per output frame (44.1 kHz) for every active voice, which
// on real hardware starved the frame (PPSSPP runs doubles natively and never showed it). Positions are now an integer
// sample index plus a float fraction; the step is a precomputed float.
struct Voice
{
	const std::int16_t* samples = nullptr;
	std::uint32_t count = 0;
	std::uint32_t position = 0;
	float fraction = 0.0f;
	float step = 0.0f;
	float volume = 0.0f;
	float pan = 0.0f;
	float leftGain = 1.0f, rightGain = 1.0f;
	bool loop = false;
	bool active = false;
};

struct StreamRing
{
	std::int16_t samples[kStreamCapacity];
	// (written by the game thread; see pspAudioStreamSubmit)
	volatile std::uint32_t written = 0;
	// (... and read by the mixer, under the voices' lock; the game thread only reads it to see how much room there is)
	volatile std::uint32_t consumed = 0;
	unsigned int index = 0;
	float phase = 0.0f;
};

// Long looping ambient sounds (sea, wind, water): two small rings the reader thread fills from SND1 files. They
// are mixed like extra mono voices; the sound cache keeps only short effects/voices.
constexpr unsigned kLoopCapacity = PSP_AUDIO_STREAM_BLOCK_SAMPLES * 2;
constexpr unsigned kLoopMask = kLoopCapacity - 1;
static_assert((kLoopCapacity & kLoopMask) == 0, "the loop ring's size is a power of two");
struct LoopRing
{
	std::int16_t samples[kLoopCapacity];
	volatile std::uint32_t written = 0;
	volatile std::uint32_t consumed = 0;
	unsigned int index = 0;
	float phase = 0.0f;
};
struct LoopState
{
	volatile bool active = false;
	float step = 0.0f, volume = 0.0f, pan = 0.0f, leftGain = 0.0f, rightGain = 0.0f;
	std::uint32_t underruns = 0;
};

Voice s_voices[kVoiceCount];
StreamRing s_stream;
LoopRing s_loopRing[PSP_AUDIO_LOOP_SLOTS];
LoopState s_loopState[PSP_AUDIO_LOOP_SLOTS];
SceLwMutexWorkarea s_mutex{};
int s_outputChannel = -1;
SceUID s_thread = -1;
volatile bool s_running = false;
__attribute__((aligned(64))) std::int16_t s_output[kOutputFrames * 2];
// (active, end, rate and volume are steered by the game thread and read by the mixer: both hold the lock)
volatile bool s_streamActive = false;
bool s_streamEnd = false;
std::uint32_t s_streamRate = 0;
float s_streamStep = 0.0f;
float s_streamVolume = 0.0f;
std::uint32_t s_streamUnderruns = 0;

bool lockVoices()
{
	return sceKernelLockLwMutex(&s_mutex, 1, nullptr) >= 0;
}

void unlockVoices()
{
	sceKernelUnlockLwMutex(&s_mutex, 1);
}

std::int16_t clampSample(float value)
{
	value = std::max(-32768.0f, std::min(32767.0f, value));
	return static_cast<std::int16_t>(value);
}

void updateVoiceGains(Voice& voice)
{
	voice.leftGain = voice.volume * (voice.pan > 0.0f ? 1.0f - voice.pan : 1.0f);
	voice.rightGain = voice.volume * (voice.pan < 0.0f ? 1.0f + voice.pan : 1.0f);
}

void updateLoopGains(LoopState& loop)
{
	loop.leftGain = loop.volume * (loop.pan > 0.0f ? 1.0f - loop.pan : 1.0f);
	loop.rightGain = loop.volume * (loop.pan < 0.0f ? 1.0f + loop.pan : 1.0f);
}

float voiceStep(std::uint32_t rate, float pitch)
{
	return static_cast<float>(rate) / static_cast<float>(kOutputRate) * pitch;
}

int audioThread(SceSize, void*)
{
	while (s_running)
	{
		std::fill(s_output, s_output + kOutputFrames * 2, 0);
		bool streamStarved = false;
		for (unsigned chunk = 0; chunk < kOutputFrames; chunk += kMixChunk)
		{
			if (!lockVoices())
				continue;
			const unsigned chunkEnd = std::min(kOutputFrames, chunk + kMixChunk);
			// (only the voices that are playing: the old loop scanned all 23 for every output frame, active or not)
			std::uint32_t activeMask = 0;
			for (int i = 0; i < kVoiceCount; ++i)
				if (s_voices[i].active)
					activeMask |= 1u << i;
			bool loopActive = false;
			for (int li = 0; li < PSP_AUDIO_LOOP_SLOTS; ++li)
				if (s_loopState[li].active)
				{
					loopActive = true;
					break;
				}
			if (activeMask || s_streamActive || loopActive)
			{
				for (unsigned frame = chunk; frame < chunkEnd; ++frame)
				{
					float left = 0.0f;
					float right = 0.0f;
					if (s_streamActive)
					{
						const std::uint32_t written = s_stream.written;
						if (s_stream.consumed < written)
						{
							const std::uint32_t i0 = s_stream.index;
							const std::uint32_t i1 = s_stream.consumed + 1 < written ? (i0 + 1) & kStreamMask : i0;
							const float s0 = s_stream.samples[i0];
							const float s1 = s_stream.samples[i1];
							const float music = (s0 + (s1 - s0) * s_stream.phase) * s_streamVolume;
							left += music;
							right += music;
							s_stream.phase += s_streamStep;
							const unsigned int advance = static_cast<unsigned int>(s_stream.phase);
							s_stream.phase -= static_cast<float>(advance);
							s_stream.consumed += advance;
							s_stream.index = (s_stream.index + advance) & kStreamMask;
							// (the last sample's phase can overshoot an empty ring: settle on its end)
							if (s_stream.consumed > written)
							{
								s_stream.consumed = written;
								s_stream.index = written & kStreamMask;
								s_stream.phase = 0.0f;
							}
						}
						else if (s_streamEnd)
							s_streamActive = false;
						else
							streamStarved = true;
					}
					for (int li = 0; li < PSP_AUDIO_LOOP_SLOTS; ++li)
					{
						LoopState& loop = s_loopState[li];
						if (!loop.active)
							continue;
						LoopRing& ring = s_loopRing[li];
						const std::uint32_t written = ring.written;
						if (ring.consumed < written)
						{
							const std::uint32_t i0 = ring.index;
							const std::uint32_t i1 = ring.consumed + 1 < written ? (i0 + 1) & kLoopMask : i0;
							const float s0 = ring.samples[i0];
							const float s1 = ring.samples[i1];
							const float sample = s0 + (s1 - s0) * ring.phase;
							left += sample * loop.leftGain;
							right += sample * loop.rightGain;
							ring.phase += loop.step;
							const unsigned int advance = static_cast<unsigned int>(ring.phase);
							ring.phase -= static_cast<float>(advance);
							ring.consumed += advance;
							ring.index = (ring.index + advance) & kLoopMask;
							if (ring.consumed > written)
							{
								ring.consumed = written;
								ring.index = written & kLoopMask;
								ring.phase = 0.0f;
							}
						}
						else if ((frame & 255u) == 0)
							++loop.underruns;
					}
					std::uint32_t mask = activeMask;
					while (mask)
					{
						const int vi = __builtin_ctz(mask);
						mask &= mask - 1;
						Voice& voice = s_voices[vi];
						if (!voice.active)
							continue;
						if (voice.position >= voice.count)
						{
							if (voice.loop)
								voice.position %= voice.count;
							else
							{
								voice.active = false;
								activeMask &= ~(1u << vi);
								continue;
							}
						}
						const std::uint32_t i0 = voice.position;
						const std::uint32_t i1 = i0 + 1 < voice.count ? i0 + 1 : (voice.loop ? 0 : i0);
						const float sample = voice.samples[i0]
							+ (voice.samples[i1] - voice.samples[i0]) * voice.fraction;
						left += sample * voice.leftGain;
						right += sample * voice.rightGain;
						voice.fraction += voice.step;
						if (voice.fraction >= 1.0f)
						{
							const std::uint32_t advance = static_cast<std::uint32_t>(voice.fraction);
							voice.fraction -= static_cast<float>(advance);
							voice.position += advance;
						}
					}
					s_output[frame * 2] = clampSample(left);
					s_output[frame * 2 + 1] = clampSample(right);
				}
			}
			unlockVoices();
		}
		if (streamStarved)
			++s_streamUnderruns;
		sceKernelDcacheWritebackRange(s_output, sizeof(s_output));
		const int result = sceAudioOutputBlocking(s_outputChannel, PSP_AUDIO_VOLUME_MAX, s_output);
		if (result < 0)
		{
			logf("audio: PSP output stopped (0x%08x)", (unsigned)result);
			s_running = false;
			break;
		}
	}
	return 0;
}

bool validVoice(int voice)
{
	return voice >= 0 && voice < kVoiceCount;
}
}

bool pspAudioDriverInit()
{
	if (s_running)
		return true;
	if (s_outputChannel >= 0 || s_thread >= 0)
		pspAudioDriverExit();
	// The initial value is the lock count; zero creates an unlocked mutex for the mixer thread.
	if (sceKernelCreateLwMutex(&s_mutex, "MWPSP audio voices", PSP_LW_MUTEX_ATTR_THFIFO, 0, nullptr) < 0)
		return false;
	s_outputChannel = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, kOutputFrames, PSP_AUDIO_FORMAT_STEREO);
	if (s_outputChannel < 0)
	{
		sceKernelDeleteLwMutex(&s_mutex);
		return false;
	}
	s_running = true;
	// (priority 0x14, above the game thread's 0x20: when a frame takes a long time on hardware the mixer must still
	// fill the audio channel's buffers, or the output underruns and crackles -- "audio cranking" on the PSP-3000)
	s_thread = sceKernelCreateThread("MWPSP audio mixer", audioThread, 0x14, 0x4000, 0, nullptr);
	if (s_thread < 0 || sceKernelStartThread(s_thread, 0, nullptr) < 0)
	{
		s_running = false;
		if (s_thread >= 0)
		{
			sceKernelDeleteThread(s_thread);
			s_thread = -1;
		}
		sceAudioChRelease(s_outputChannel);
		s_outputChannel = -1;
		sceKernelDeleteLwMutex(&s_mutex);
		return false;
	}
	return true;
}

void pspAudioDriverExit()
{
	if (!s_running && s_outputChannel < 0)
		return;
	s_running = false;
	if (s_thread >= 0)
	{
		sceKernelWaitThreadEnd(s_thread, nullptr);
		sceKernelDeleteThread(s_thread);
		s_thread = -1;
	}
	if (s_outputChannel >= 0)
	{
		sceAudioChRelease(s_outputChannel);
		s_outputChannel = -1;
	}
	if (lockVoices())
	{
		for (Voice& voice : s_voices)
			voice = Voice{};
		s_streamActive = false;
		s_streamEnd = false;
		s_stream.written = 0;
		s_stream.consumed = 0;
		s_stream.index = 0;
		s_stream.phase = 0.0f;
		for (int i = 0; i < PSP_AUDIO_LOOP_SLOTS; ++i)
		{
			s_loopState[i] = LoopState{};
			s_loopRing[i] = LoopRing{};
		}
		unlockVoices();
	}
	sceKernelDeleteLwMutex(&s_mutex);
}

int pspAudioVoiceStart(const std::int16_t* mono, std::uint32_t samples, std::uint32_t rate,
	float volume, float pan, bool loop, float pitch)
{
	if (!s_running || !mono || !samples || !rate || !std::isfinite(volume) || !std::isfinite(pan)
		|| !std::isfinite(pitch) || pitch <= 0.0f)
		return -1;
	if (!lockVoices())
		return -1;
	for (int i = 0; i < kVoiceCount; ++i)
		if (!s_voices[i].active)
		{
			s_voices[i].samples = mono;
			s_voices[i].count = samples;
			s_voices[i].position = 0;
			s_voices[i].fraction = 0.0f;
			s_voices[i].step = voiceStep(rate, std::max(0.25f, std::min(4.0f, pitch)));
			s_voices[i].volume = std::max(0.0f, volume);
			s_voices[i].pan = std::max(-1.0f, std::min(1.0f, pan));
			updateVoiceGains(s_voices[i]);
			s_voices[i].loop = loop;
			s_voices[i].active = true;
			unlockVoices();
			return i;
		}
	unlockVoices();
	return -1;
}

bool pspAudioVoicePlaying(int voice)
{
	if (!validVoice(voice) || !lockVoices())
		return false;
	const bool active = s_voices[voice].active;
	unlockVoices();
	return active;
}

std::uint32_t pspAudioVoicePosition(int voice)
{
	if (!validVoice(voice) || !lockVoices())
		return 0;
	const std::uint32_t position = s_voices[voice].position;
	unlockVoices();
	return position;
}

void pspAudioVoiceStop(int voice)
{
	if (!validVoice(voice) || !lockVoices())
		return;
	s_voices[voice] = Voice{};
	unlockVoices();
}

void pspAudioVoiceSetMix(int voice, float volume, float pan)
{
	if (!validVoice(voice) || !std::isfinite(volume) || !std::isfinite(pan) || !lockVoices())
		return;
	s_voices[voice].volume = std::max(0.0f, volume);
	s_voices[voice].pan = std::max(-1.0f, std::min(1.0f, pan));
	updateVoiceGains(s_voices[voice]);
	unlockVoices();
}

bool pspAudioStreamBegin(std::uint32_t rate, float volume)
{
	if (!s_running || !rate || rate > 48000 || !std::isfinite(volume) || !lockVoices())
		return false;
	s_stream.written = 0;
	s_stream.consumed = 0;
	s_stream.index = 0;
	s_stream.phase = 0.0f;
	s_streamRate = rate;
	s_streamStep = static_cast<float>(rate) / static_cast<float>(kOutputRate);
	s_streamVolume = std::max(0.0f, volume);
	s_streamEnd = false;
	s_streamUnderruns = 0;
	s_streamActive = true;
	unlockVoices();
	return true;
}

bool pspAudioStreamSubmit(const std::int16_t* mono, std::uint32_t samples)
{
	// (the mixer reads the ring and the game thread writes it, each own end of it: submitting copies the samples and
	// publishes them, never waiting for the mixer to finish a block)
	if (!s_running || !s_streamActive || !mono || !samples || samples > PSP_AUDIO_STREAM_BLOCK_SAMPLES)
		return false;
	const std::uint32_t written = s_stream.written;
	const std::uint32_t freeSamples = kStreamCapacity - (written - s_stream.consumed);
	if (samples > freeSamples)
		return false;
	const unsigned int at = written & kStreamMask;
	const unsigned int first = std::min<std::uint32_t>(samples, kStreamCapacity - at);
	std::copy(mono, mono + first, s_stream.samples + at);
	std::copy(mono + first, mono + samples, s_stream.samples);
	__sync_synchronize();
	s_stream.written = written + samples;
	return true;
}

void pspAudioStreamFinish()
{
	if (!lockVoices())
		return;
	s_streamEnd = true;
	unlockVoices();
}

void pspAudioStreamSetVolume(float volume)
{
	if (!std::isfinite(volume) || !lockVoices())
		return;
	s_streamVolume = std::max(0.0f, volume);
	unlockVoices();
}

void pspAudioStreamStop()
{
	if (!lockVoices())
		return;
	s_streamActive = false;
	s_streamEnd = false;
	s_stream.written = 0;
	s_stream.consumed = 0;
	s_stream.index = 0;
	s_stream.phase = 0.0f;
	unlockVoices();
}

std::uint32_t pspAudioStreamUnderruns()
{
	if (!lockVoices())
		return 0;
	const std::uint32_t underruns = s_streamUnderruns;
	unlockVoices();
	return underruns;
}

bool pspAudioLoopStreamBegin(int slot, std::uint32_t rate, float volume, float pan)
{
	if (!s_running || slot < 0 || slot >= PSP_AUDIO_LOOP_SLOTS || !rate || rate > 48000
		|| !std::isfinite(volume) || !std::isfinite(pan) || !lockVoices())
		return false;
	LoopRing& ring = s_loopRing[slot];
	ring.written = 0;
	ring.consumed = 0;
	ring.index = 0;
	ring.phase = 0.0f;
	LoopState& loop = s_loopState[slot];
	loop.step = static_cast<float>(rate) / static_cast<float>(kOutputRate);
	loop.volume = std::max(0.0f, volume);
	loop.pan = std::max(-1.0f, std::min(1.0f, pan));
	updateLoopGains(loop);
	loop.underruns = 0;
	loop.active = true;
	unlockVoices();
	return true;
}

std::uint32_t pspAudioLoopStreamFree(int slot)
{
	if (slot < 0 || slot >= PSP_AUDIO_LOOP_SLOTS || !lockVoices())
		return 0;
	const std::uint32_t written = s_loopRing[slot].written;
	const std::uint32_t consumed = s_loopRing[slot].consumed;
	const std::uint32_t used = written - consumed;
	const std::uint32_t freeSamples = used >= kLoopCapacity ? 0 : kLoopCapacity - used;
	unlockVoices();
	return freeSamples;
}

bool pspAudioLoopStreamSubmit(int slot, const std::int16_t* mono, std::uint32_t samples)
{
	if (!mono || samples > kLoopCapacity || slot < 0 || slot >= PSP_AUDIO_LOOP_SLOTS || !lockVoices())
		return false;
	LoopRing& ring = s_loopRing[slot];
	if (!s_loopState[slot].active)
	{
		unlockVoices();
		return false;
	}
	const std::uint32_t written = ring.written;
	const std::uint32_t used = written - ring.consumed;
	if (samples > kLoopCapacity - used)
	{
		unlockVoices();
		return false;
	}
	const unsigned int at = written & kLoopMask;
	const unsigned int first = std::min<std::uint32_t>(samples, kLoopCapacity - at);
	std::copy(mono, mono + first, ring.samples + at);
	std::copy(mono + first, mono + samples, ring.samples);
	__sync_synchronize();
	ring.written = written + samples;
	unlockVoices();
	return true;
}

void pspAudioLoopStreamSetMix(int slot, float volume, float pan)
{
	if (slot < 0 || slot >= PSP_AUDIO_LOOP_SLOTS || !std::isfinite(volume) || !std::isfinite(pan) || !lockVoices())
		return;
	LoopState& loop = s_loopState[slot];
	loop.volume = std::max(0.0f, volume);
	loop.pan = std::max(-1.0f, std::min(1.0f, pan));
	updateLoopGains(loop);
	unlockVoices();
}

void pspAudioLoopStreamStop(int slot)
{
	if (slot < 0 || slot >= PSP_AUDIO_LOOP_SLOTS || !lockVoices())
		return;
	LoopState& loop = s_loopState[slot];
	loop.active = false;
	LoopRing& ring = s_loopRing[slot];
	ring.written = 0;
	ring.consumed = 0;
	ring.index = 0;
	ring.phase = 0.0f;
	unlockVoices();
}

bool pspAudioLoopStreamActive(int slot)
{
	if (slot < 0 || slot >= PSP_AUDIO_LOOP_SLOTS || !lockVoices())
		return false;
	const bool active = s_loopState[slot].active;
	unlockVoices();
	return active;
}

std::uint32_t pspAudioLoopStreamUnderruns(int slot)
{
	if (slot < 0 || slot >= PSP_AUDIO_LOOP_SLOTS || !lockVoices())
		return 0;
	const std::uint32_t underruns = s_loopState[slot].underruns;
	unlockVoices();
	return underruns;
}
