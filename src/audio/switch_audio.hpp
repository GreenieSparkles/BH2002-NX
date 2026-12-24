#pragma once
#include "xm_player.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace bh2::core { struct Bh2SoundCommand; class Bh2Engine; }

namespace bh2::audio {

class SwitchAudio {
public:
    bool Init();
    void Shutdown();

    void Bind(const bh2::core::Bh2Engine& engine);
    void Apply(std::vector<bh2::core::Bh2SoundCommand>& commands);
    void StopAll();
    void SetMasterVolume(float vol);
    void SetEnabled(bool enabled);

    // Original menu UI sound bank (Fichas/sfx/sonidos.dat)
    bool LoadUiBank(const std::string& relPath);
    void PlayUiSfx(int index);

    // Background FastTracker II (.xm) music playback (Menu.xm / preludio.xm)
    bool PlayMusic(const std::string& relPath, bool loop = true);
    void StopMusic();
    void SetMusicEnabled(bool enabled);
    void SetMusicVolume(float vol);

    // Must be called once per frame on Switch to feed audout buffers.
    void Update();

private:
    struct Buffer {
        std::vector<int16_t> samples; // resampled mono 48kHz
        float volume = 1.0f;
        bool playing = false;
        bool looping = false;
        bool paused = false;
        size_t pos = 0;
    };

    Buffer m_buffers[68];
    std::vector<Buffer> m_uiBank;
    XmPlayer m_xm;
    bool m_musicEnabled = true;
    bool m_musicPlaying = false;
    std::string m_musicPath;
    float m_masterVolume = 1.0f;
    bool m_enabled = true;
    bool m_initialized = false;
};

} // namespace bh2::audio
