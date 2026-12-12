#pragma once

#include <cstdint>

constexpr std::uint32_t PSP_AUDIO_STREAM_BLOCK_SAMPLES = 4096;

// PSP PCM voice output. Samples remain owned by the caller until the voice stops.
bool pspAudioDriverInit();
void pspAudioDriverExit();
int pspAudioVoiceStart(const std::int16_t* mono, std::uint32_t samples, std::uint32_t rate,
	float volume, float pan, bool loop, float pitch);
bool pspAudioVoicePlaying(int voice);
std::uint32_t pspAudioVoicePosition(int voice);
void pspAudioVoiceStop(int voice);
void pspAudioVoiceSetMix(int voice, float volume, float pan);
bool pspAudioStreamBegin(std::uint32_t rate, float volume);
bool pspAudioStreamSubmit(const std::int16_t* mono, std::uint32_t samples);
void pspAudioStreamFinish();
void pspAudioStreamSetVolume(float volume);
void pspAudioStreamStop();
std::uint32_t pspAudioStreamUnderruns();
