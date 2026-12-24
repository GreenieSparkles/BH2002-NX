#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace bh2::audio {

class XmPlayer {
public:
    bool Load(const std::vector<uint8_t>& data);
    void Unload();
    bool IsLoaded() const { return m_loaded; }

    void Reset();
    void SetLooping(bool loop) { m_looping = loop; }
    void SetVolume(float vol) { m_volume = vol; }

    // Mix `frames` stereo samples (interleaved L, R) into `outLR` (added on top).
    void Mix(float* outLR, int frames, int sampleRate = 48000);

private:
    struct Note {
        uint8_t note = 0;       // 1..96, 97 = key off
        uint8_t inst = 0;
        uint8_t vol = 0;
        uint8_t eff = 0;
        uint8_t param = 0;
    };

    struct Pattern {
        int rows = 64;
        std::vector<Note> data; // rows * numChannels
    };

    struct Sample {
        std::vector<float> pcm;
        uint32_t loopStart = 0;
        uint32_t loopLen = 0;
        uint8_t loopType = 0; // 0=none, 1=forward, 2=pingpong
        uint8_t volume = 64;
        int8_t finetune = 0;
        uint8_t panning = 128;
        int8_t relNote = 0;
    };

    struct EnvPoint {
        uint16_t tick = 0;
        uint16_t val = 0;
    };

    struct Instrument {
        uint8_t sampleMap[96]{};
        std::vector<Sample> samples;
        std::vector<EnvPoint> volEnv;
        uint8_t volSustain = 0;
        uint8_t volLoopStart = 0;
        uint8_t volLoopEnd = 0;
        uint8_t volEnvFlags = 0; // bit0=on, bit1=sustain, bit2=loop
        uint16_t fadeout = 0;
    };

    struct Channel {
        int instIdx = -1;
        int sampIdx = -1;
        bool active = false;
        bool keyOn = false;
        double pos = 0.0;
        double step = 0.0;
        bool reverse = false;
        float period = 4608.0f;
        float targetPeriod = 4608.0f;
        float vol = 64.0f;
        float pan = 0.5f;
        float fadeoutVol = 1.0f;
        int envTick = 0;
        uint8_t lastEff = 0;
        uint8_t lastParam = 0;
        uint8_t portaSpeed = 0;
        uint8_t volSlideMem = 0;
    };

    bool m_loaded = false;
    bool m_looping = true;
    float m_volume = 0.55f;

    int m_songLen = 0;
    int m_restartPos = 0;
    int m_numChannels = 0;
    int m_defaultTempo = 6;
    int m_defaultBpm = 125;
    bool m_linearFreq = true;

    std::vector<uint8_t> m_order;
    std::vector<Pattern> m_patterns;
    std::vector<Instrument> m_instruments;
    std::vector<Channel> m_channels;

    int m_curOrder = 0;
    int m_curRow = 0;
    int m_curTick = 0;
    int m_tempo = 6;
    int m_bpm = 125;
    int m_samplesUntilTick = 0;
    int m_jumpOrder = -1;
    int m_breakRow = -1;

    void ProcessTick(int sampleRate);
    void ProcessRow(int sampleRate);
    void UpdateChannelStep(Channel& ch, int sampleRate);
    float EvalVolEnv(const Instrument& ins, int tick) const;
};

} // namespace bh2::audio
