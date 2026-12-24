#include "ini.hpp"
#include "../platform/fs.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace bh2::assets {

static std::string Trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

bool Settings::Load(const std::string& absPath) {
    std::vector<uint8_t> bytes;
    if (!fs::ReadAbsBytes(absPath, bytes)) return false;
    std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    std::istringstream ss(text);
    std::string line;
    while (std::getline(ss, line)) {
        line = Trim(line);
        if (line.empty() || line[0] == '[' || line[0] == ';' || line[0] == '#') continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = Trim(line.substr(0, eq));
        std::string v = Trim(line.substr(eq + 1));
        std::transform(k.begin(), k.end(), k.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (k == "resx") {
            int rx = std::atoi(v.c_str());
            if (rx == 640 || rx == 800 || rx == 1024) windowSize = rx;
        } else if (k == "music") musicOn = (std::atoi(v.c_str()) != 0);
        else if (k == "fx") fxOn = (std::atoi(v.c_str()) != 0);
        else if (k == "mousemode") mouseMode = (std::atoi(v.c_str()) != 0);
        else if (k == "mouseinvert") invertY = (std::atoi(v.c_str()) != 0);
        else if (k == "directmouseaim") directAim = (std::atoi(v.c_str()) != 0);
        else if (k == "highresolution") highRes = (std::atoi(v.c_str()) != 0);
        else if (k == "widescreen") widescreen = (std::atoi(v.c_str()) != 0);
        else if (k == "crosshair") showCrosshair = (std::atoi(v.c_str()) != 0);
        else if (k == "radar") showRadar = (std::atoi(v.c_str()) != 0);
        else if (k == "gyro") gyroEnabled = (std::atoi(v.c_str()) != 0);
        else if (k == "mousesensitivity") {
            float s = static_cast<float>(std::atof(v.c_str()));
            if (s >= 0.2f && s <= 4.0f) sensitivity = s;
        } else if (k == "gyroscale") {
            float g = static_cast<float>(std::atof(v.c_str()));
            if (g >= 0.5f && g <= 8.0f) gyroScale = g;
            else gyroScale = 2.5f; // migrate legacy 2..30 scale cleanly
        } else if (k == "filterdistantsoldiers") filterDistantSoldiers = (std::atoi(v.c_str()) != 0);
        else if (k == "language") {
            std::string lv = v;
            std::transform(lv.begin(), lv.end(), lv.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            language = (lv == "vi") ? "vi" : "en";
        }
    }
    return true;
}

bool Settings::Save(const std::string& absPath) const {
    char buf[512];
    int n = std::snprintf(
        buf, sizeof(buf),
        "[SCREEN]\n"
        "ResX=%d\n"
        "ResY=%d\n\n"
        "[SETTINGS]\n"
        "Resolution=0\n"
        "Music=%d\n"
        "Fx=%d\n"
        "MouseMode=%d\n"
        "MouseInvert=%d\n"
        "Texturas=0\n\n"
        "[UNITY]\n"
        "DisplayMode=0\n"
        "MouseSensitivity=%.2f\n"
        "Crosshair=%d\n"
        "DirectMouseAim=%d\n"
        "HighResolution=%d\n"
        "Language=%s\n\n"
        "[SWITCH]\n"
        "Widescreen=%d\n"
        "Radar=%d\n"
        "Gyro=%d\n"
        "GyroScale=%.2f\n"
        "FilterDistantSoldiers=%d\n",
        windowSize, (windowSize * 3) / 4,
        musicOn ? 1 : 0,
        fxOn ? 1 : 0,
        mouseMode ? 1 : 0,
        invertY ? 1 : 0,
        sensitivity,
        showCrosshair ? 1 : 0,
        directAim ? 1 : 0,
        highRes ? 1 : 0,
        language.c_str(),
        widescreen ? 1 : 0,
        showRadar ? 1 : 0,
        gyroEnabled ? 1 : 0,
        gyroScale,
        filterDistantSoldiers ? 1 : 0);
    if (n <= 0) return false;
    return fs::WriteAbsBytes(absPath, buf, static_cast<size_t>(n));
}

} // namespace bh2::assets
