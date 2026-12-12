#include "platform/audio_psp.hpp"

#include <algorithm>
#include <cmath>

#include <pspaudio.h>
#include <pspthreadman.h>
#include <psputils.h>

namespace
{
constexpr int kVoiceCount = 23;
constexpr unsigned kOutputFrames = 1024;
constexpr unsigned kOutputRate = 44100;
constexpr unsigned kStreamBlocks = 3;

struct Voice
{
	const std::int16_t* samples = nullptr;
	std::uint32_t count = 0;
	std::uint32_t rate = 0;
	double position = 0.0;
	float volume = 0.0f;
	float pan = 0.0f;
	float pitch = 1.0f;
	bool loop = false;
	bool active = false;
};

struct StreamBlock
{
	std::int16_t samples[PSP_AUDIO_STREAM_BLOCK_SAMPLES];
	std::uint32_t count = 0;
	int state = 0;
};

Voice s_voices[kVoiceCount];
StreamBlock s_stream[kStreamBlocks];
SceLwMutexWorkarea s_mutex{};
int s_outputChannel = -1;
SceUID s_thread = -1;
volatile bool s_running = false;
__attribute__((aligned(64))) std::int16_t s_output[kOutputFrames * 2];
bool s_streamActive = false;
bool s_streamEnd = false;
std::uint32_t s_streamRate = 0;
float s_streamVolume = 0.0f;
int s_streamCurrent = -1;
double s_streamPosition = 0.0;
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

int audioThread(SceSize, void*)
{
	while (s_running)
	{
		std::fill(s_output, s_output + kOutputFrames * 2, 0);
		bool streamStarved = false;
		if (lockVoices())
		{
			for (unsigned frame = 0; frame < kOutputFrames; ++frame)
			{
				float left = 0.0f;
				float right = 0.0f;
				float music = 0.0f;
				if (s_streamActive)
				{
					while (s_streamCurrent >= 0 && s_streamPosition >= s_stream[s_streamCurrent].count)
					{
						s_streamPosition -= s_stream[s_streamCurrent].count;
						s_stream[s_streamCurrent].state = 0;
						s_stream[s_streamCurrent].count = 0;
						s_streamCurrent = -1;
					}
					if (s_streamCurrent < 0)
						for (unsigned b = 0; b < kStreamBlocks; ++b)
							if (s_stream[b].state == 1)
							{
								s_stream[b].state = 2;
								s_streamCurrent = static_cast<int>(b);
								break;
							}
					if (s_streamCurrent >= 0)
					{
						const StreamBlock& block = s_stream[s_streamCurrent];
						const std::uint32_t i0 = static_cast<std::uint32_t>(s_streamPosition);
						const std::uint32_t i1 = i0 + 1 < block.count ? i0 + 1 : i0;
						const float fraction = static_cast<float>(s_streamPosition - i0);
						music = (block.samples[i0] + (block.samples[i1] - block.samples[i0]) * fraction) * s_streamVolume;
						s_streamPosition += static_cast<double>(s_streamRate) / kOutputRate;
					}
					else if (s_streamEnd)
						s_streamActive = false;
					else
						streamStarved = true;
				}
				for (Voice& voice : s_voices)
				{
					if (!voice.active)
						continue;
					if (voice.position >= voice.count)
					{
						if (voice.loop)
							voice.position = std::fmod(voice.position, static_cast<double>(voice.count));
						else
						{
							voice.active = false;
							continue;
						}
					}
					const std::uint32_t i0 = static_cast<std::uint32_t>(voice.position);
					const std::uint32_t i1 = i0 + 1 < voice.count ? i0 + 1 : (voice.loop ? 0 : i0);
					const float fraction = static_cast<float>(voice.position - i0);
					const float sample = voice.samples[i0] + (voice.samples[i1] - voice.samples[i0]) * fraction;
					const float gain = voice.volume;
					left += sample * gain * (voice.pan > 0.0f ? 1.0f - voice.pan : 1.0f);
					right += sample * gain * (voice.pan < 0.0f ? 1.0f + voice.pan : 1.0f);
					voice.position += static_cast<double>(voice.rate) / kOutputRate * voice.pitch;
				}
				left += music;
				right += music;
				s_output[frame * 2] = clampSample(left);
				s_output[frame * 2 + 1] = clampSample(right);
			}
			if (streamStarved)
				++s_streamUnderruns;
			unlockVoices();
		}
		sceKernelDcacheWritebackRange(s_output, sizeof(s_output));
		const int result = sceAudioOutputBlocking(s_outputChannel, PSP_AUDIO_VOLUME_MAX, s_output);
		if (result < 0)
		{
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
	s_thread = sceKernelCreateThread("MWPSP audio mixer", audioThread, 0x20, 0x4000, 0, nullptr);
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
		for (StreamBlock& block : s_stream)
			block = StreamBlock{};
		s_streamActive = false;
		s_streamEnd = false;
		s_streamCurrent = -1;
		s_streamPosition = 0.0;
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
			s_voices[i].rate = rate;
			s_voices[i].position = 0.0;
			s_voices[i].volume = std::max(0.0f, volume);
			s_voices[i].pan = std::max(-1.0f, std::min(1.0f, pan));
			s_voices[i].pitch = std::max(0.25f, std::min(4.0f, pitch));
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
	const std::uint32_t position = static_cast<std::uint32_t>(s_voices[voice].position);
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
	unlockVoices();
}

bool pspAudioStreamBegin(std::uint32_t rate, float volume)
{
	if (!s_running || !rate || rate > 48000 || !std::isfinite(volume) || !lockVoices())
		return false;
	for (StreamBlock& block : s_stream)
		block = StreamBlock{};
	s_streamRate = rate;
	s_streamVolume = std::max(0.0f, volume);
	s_streamEnd = false;
	s_streamCurrent = -1;
	s_streamPosition = 0.0;
	s_streamUnderruns = 0;
	s_streamActive = true;
	unlockVoices();
	return true;
}

bool pspAudioStreamSubmit(const std::int16_t* mono, std::uint32_t samples)
{
	if (!s_running || !mono || !samples || samples > PSP_AUDIO_STREAM_BLOCK_SAMPLES || !lockVoices())
		return false;
	for (StreamBlock& block : s_stream)
		if (block.state == 0)
		{
			std::copy(mono, mono + samples, block.samples);
			block.count = samples;
			block.state = 1;
			unlockVoices();
			return true;
		}
	unlockVoices();
	return false;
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
	s_streamCurrent = -1;
	s_streamPosition = 0.0;
	for (StreamBlock& block : s_stream)
		block = StreamBlock{};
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
