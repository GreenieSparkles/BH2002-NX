#include "switch_audio.hpp"
#include "../core/bh2_engine.hpp"
#include "../platform/fs.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef __SWITCH__
#include <switch.h>
#endif

namespace bh2::audio {

static constexpr int kSampleRate = 48000;
static constexpr int kChannels = 2;
static constexpr int kFramesPerBuf = 1024;
static constexpr int kNumAudioBufs = 3;

#ifdef __SWITCH__
alignas(0x1000) static int16_t g_pcmBufs[kNumAudioBufs][kFramesPerBuf * kChannels];
static AudioOutBuffer g_audBufs[kNumAudioBufs];
static float g_mixBuf[kFramesPerBuf * kChannels];
#endif

static float MillibelsToGain(int mb) {
    if (mb <= -10000) return 0.0f;
    float g = std::pow(10.0f, static_cast<float>(mb) / 2000.0f);
    return std::clamp(g, 0.0f, 1.0f);
}

static int32_t ReadI32LE(const uint8_t* p) {
    return static_cast<int32_t>(
        static_cast<uint32_t>(p[0]) |
        (static_cast<uint32_t>(p[1]) << 8) |
        (static_cast<uint32_t>(p[2]) << 16) |
        (static_cast<uint32_t>(p[3]) << 24));
}

bool SwitchAudio::Init() {
#ifdef __SWITCH__
    if (R_FAILED(audoutInitialize())) return false;
    if (R_FAILED(audoutStartAudioOut())) {
        audoutExit();
        return false;
    }
    for (int i = 0; i < kNumAudioBufs; ++i) {
        std::memset(g_pcmBufs[i], 0, sizeof(g_pcmBufs[i]));
        g_audBufs[i].next = nullptr;
        g_audBufs[i].buffer = g_pcmBufs[i];
        g_audBufs[i].buffer_size = sizeof(g_pcmBufs[i]);
        g_audBufs[i].data_size = sizeof(g_pcmBufs[i]);
        g_audBufs[i].data_offset = 0;
        audoutAppendAudioOutBuffer(&g_audBufs[i]);
    }
#endif
    m_initialized = true;
    return true;
}

void SwitchAudio::Shutdown() {
    if (!m_initialized) return;
    StopAll();
    StopMusic();
#ifdef __SWITCH__
    audoutStopAudioOut();
    audoutExit();
#endif
    m_initialized = false;
}

bool SwitchAudio::LoadUiBank(const std::string& relPath) {
    m_uiBank.clear();
    std::vector<uint8_t> d;
    if (!bh2::fs::ReadAllBytes(relPath, d) || d.size() < 24) return false;

    int count = ReadI32LE(d.data()) / 4;
    if (count <= 0 || count > 64) return false;
    m_uiBank.resize(static_cast<size_t>(count));

    for (int i = 0; i < count; ++i) {
        int off = ReadI32LE(d.data() + i * 4);
        if (off <= 0 || static_cast<size_t>(off + 24) > d.size()) continue;
        int byteLen = ReadI32LE(d.data() + off);
        int rate = ReadI32LE(d.data() + off + 12);
        int bits = ReadI32LE(d.data() + off + 16);
        int dataOff = off + 24;
        byteLen = std::min(byteLen, static_cast<int>(d.size()) - dataOff);
        if (rate <= 0 || byteLen <= 0 || (bits != 8 && bits != 16)) continue;

        int inSamples = (bits == 16) ? (byteLen / 2) : byteLen;
        double ratio = static_cast<double>(kSampleRate) / static_cast<double>(rate);
        size_t outLen = static_cast<size_t>(static_cast<double>(inSamples) * ratio);
        auto& b = m_uiBank[i];
        b.samples.resize(outLen);
        for (size_t j = 0; j < outLen; ++j) {
            double srcPos = static_cast<double>(j) / ratio;
            size_t idx = std::min(static_cast<size_t>(srcPos), static_cast<size_t>(inSamples - 1));
            float s = 0.0f;
            if (bits == 16) {
                int16_t raw = static_cast<int16_t>(
                    static_cast<uint16_t>(d[dataOff + idx * 2]) |
                    (static_cast<uint16_t>(d[dataOff + idx * 2 + 1]) << 8));
                s = static_cast<float>(raw) / 32768.0f;
            } else {
                s = (static_cast<float>(d[dataOff + idx]) - 128.0f) / 128.0f;
            }
            b.samples[j] = static_cast<int16_t>(std::clamp(s * 32767.0f, -32767.0f, 32767.0f));
        }
        b.volume = 0.75f;
    }
    return true;
}

void SwitchAudio::PlayUiSfx(int index) {
    if (!m_enabled || index < 0 || index >= static_cast<int>(m_uiBank.size())) return;
    auto& b = m_uiBank[index];
    if (b.samples.empty()) return;
    b.pos = 0;
    b.looping = false;
    b.paused = false;
    b.playing = true;
}

void SwitchAudio::Bind(const bh2::core::Bh2Engine& engine) {
    StopAll();
    for (int i = 0; i < 68; ++i) {
        auto& b = m_buffers[i];
        b.samples.clear();
        b.playing = false;
        b.looping = false;
        b.paused = false;
        b.pos = 0;
        b.volume = 1.0f;

        const auto& sd = engine.SoundData[i];
        if (!sd || sd->Samples.empty() || sd->SampleRate <= 0) continue;

        double ratio = static_cast<double>(kSampleRate) / static_cast<double>(sd->SampleRate);
        size_t outLen = static_cast<size_t>(static_cast<double>(sd->Samples.size()) * ratio);
        b.samples.resize(outLen);
        size_t inLen = sd->Samples.size();
        for (size_t j = 0; j < outLen; ++j) {
            double srcPos = static_cast<double>(j) / ratio;
            size_t idx = static_cast<size_t>(srcPos);
            float frac = static_cast<float>(srcPos - static_cast<double>(idx));
            float s0 = (static_cast<float>(sd->Samples[std::min(idx, inLen - 1)]) - 128.0f) / 128.0f;
            float s1 = (static_cast<float>(sd->Samples[std::min(idx + 1, inLen - 1)]) - 128.0f) / 128.0f;
            float s = s0 + (s1 - s0) * frac;
            b.samples[j] = static_cast<int16_t>(std::clamp(s * 32767.0f, -32767.0f, 32767.0f));
        }
        b.volume = MillibelsToGain(sd->InitialVolume);
    }
}

void SwitchAudio::Apply(std::vector<bh2::core::Bh2SoundCommand>& commands) {
    for (const auto& cmd : commands) {
        if (cmd.Buffer < 0 || cmd.Buffer >= 68) continue;
        auto& b = m_buffers[cmd.Buffer];
        if (b.samples.empty()) continue;
        switch (cmd.Type) {
            case bh2::core::Bh2SoundCommandType::Play:
                b.looping = (cmd.Value & 1) != 0;
                if (b.paused) {
                    b.paused = false;
                    b.playing = true;
                } else if (!b.playing) {
                    b.pos = 0;
                    b.playing = true;
                }
                break;
            case bh2::core::Bh2SoundCommandType::Stop:
                if (b.playing) {
                    b.playing = false;
                    b.paused = true;
                }
                break;
            case bh2::core::Bh2SoundCommandType::SetVolume:
                b.volume = MillibelsToGain(cmd.Value);
                break;
        }
    }
    commands.clear();
}

void SwitchAudio::StopAll() {
    for (auto& b : m_buffers) {
        b.playing = false;
        b.paused = false;
        b.pos = 0;
    }
}

void SwitchAudio::SetMasterVolume(float vol) {
    m_masterVolume = std::clamp(vol, 0.0f, 1.0f);
}

void SwitchAudio::SetEnabled(bool enabled) {
    m_enabled = enabled;
}

bool SwitchAudio::PlayMusic(const std::string& relPath, bool loop) {
    if (m_musicPlaying && m_musicPath == relPath && m_xm.IsLoaded()) {
        return true;
    }
    std::vector<uint8_t> data;
    if (!bh2::fs::ReadAllBytes(relPath, data)) return false;
    if (!m_xm.Load(data)) return false;
    m_xm.SetLooping(loop);
    m_musicPath = relPath;
    m_musicPlaying = true;
    return true;
}

void SwitchAudio::StopMusic() {
    m_musicPlaying = false;
    m_musicPath.clear();
    m_xm.Unload();
}

void SwitchAudio::SetMusicEnabled(bool enabled) {
    m_musicEnabled = enabled;
}

void SwitchAudio::SetMusicVolume(float vol) {
    m_xm.SetVolume(std::clamp(vol, 0.0f, 1.0f));
}

void SwitchAudio::Update() {
#ifdef __SWITCH__
    if (!m_initialized) return;
    AudioOutBuffer* released = nullptr;
    u32 releasedCount = 0;
    while (R_SUCCEEDED(audoutGetReleasedAudioOutBuffer(&released, &releasedCount)) && released != nullptr) {
        std::memset(g_mixBuf, 0, sizeof(g_mixBuf));

        if (m_musicEnabled && m_musicPlaying && m_xm.IsLoaded() && m_masterVolume > 0.001f) {
            m_xm.Mix(g_mixBuf, kFramesPerBuf, kSampleRate);
        }

        if (m_enabled && m_masterVolume > 0.001f) {
            for (int f = 0; f < kFramesPerBuf; ++f) {
                float sfx = 0.0f;
                for (int i = 0; i < 68; ++i) {
                    auto& b = m_buffers[i];
                    if (!b.playing || b.samples.empty()) continue;
                    sfx += (static_cast<float>(b.samples[b.pos]) / 32768.0f) * b.volume;
                    ++b.pos;
                    if (b.pos >= b.samples.size()) {
                        if (b.looping) {
                            b.pos = 0;
                        } else {
                            b.pos = 0;
                            b.playing = false;
                        }
                    }
                }
                for (auto& b : m_uiBank) {
                    if (!b.playing || b.samples.empty()) continue;
                    sfx += (static_cast<float>(b.samples[b.pos]) / 32768.0f) * b.volume;
                    ++b.pos;
                    if (b.pos >= b.samples.size()) {
                        b.pos = 0;
                        b.playing = false;
                    }
                }
                // Punchy original mix with gentle tanh soft-clipping
                sfx = std::tanh(sfx * 0.90f);
                g_mixBuf[f * 2 + 0] += sfx;
                g_mixBuf[f * 2 + 1] += sfx;
            }
        }

        int16_t* dst = static_cast<int16_t*>(released->buffer);
        for (int i = 0; i < kFramesPerBuf * kChannels; ++i) {
            float v = std::clamp(g_mixBuf[i] * m_masterVolume, -1.0f, 1.0f);
            dst[i] = static_cast<int16_t>(v * 32767.0f);
        }
        audoutAppendAudioOutBuffer(released);
    }
#endif
}

} // namespace bh2::audio
