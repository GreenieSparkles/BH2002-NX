#pragma once
#include <string>

namespace bh2::assets {

struct Settings {
    int windowSize = 640;       // 640 / 800 / 1024
    bool musicOn = true;
    bool fxOn = true;
    bool mouseMode = false;
    bool invertY = false;
    bool directAim = true;
    bool highRes = true;
    bool widescreen = true;     // 16:9 default, '-' toggles 4:3
    bool showCrosshair = true;
    bool showRadar = true;
    bool gyroEnabled = false;
    float sensitivity = 1.0f;
    float gyroScale = 2.5f;
    bool filterDistantSoldiers = true;
    std::string language = "en"; // "en" (default) or "vi"

    bool Load(const std::string& absPath);
    bool Save(const std::string& absPath) const;
};

} // namespace bh2::assets
