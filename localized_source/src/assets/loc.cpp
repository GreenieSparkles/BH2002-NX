#include "loc.hpp"
#include "../platform/fs.hpp"
#include <cstdlib>
#include <sstream>

namespace bh2::assets {

std::vector<uint32_t> Localization::DecodeUtf8(const std::string& s) {
    std::vector<uint32_t> out;
    out.reserve(s.size());
    size_t i = 0;
    const size_t n = s.size();
    while (i < n) {
        uint8_t b0 = static_cast<uint8_t>(s[i]);
        if (b0 < 0x80) {
            out.push_back(b0);
            ++i;
        } else if ((b0 & 0xE0) == 0xC0 && i + 1 < n) {
            uint8_t b1 = static_cast<uint8_t>(s[i + 1]);
            out.push_back(((b0 & 0x1F) << 6) | (b1 & 0x3F));
            i += 2;
        } else if ((b0 & 0xF0) == 0xE0 && i + 2 < n) {
            uint8_t b1 = static_cast<uint8_t>(s[i + 1]);
            uint8_t b2 = static_cast<uint8_t>(s[i + 2]);
            out.push_back(((b0 & 0x0F) << 12) | ((b1 & 0x3F) << 6) | (b2 & 0x3F));
            i += 3;
        } else if ((b0 & 0xF8) == 0xF0 && i + 3 < n) {
            uint8_t b1 = static_cast<uint8_t>(s[i + 1]);
            uint8_t b2 = static_cast<uint8_t>(s[i + 2]);
            uint8_t b3 = static_cast<uint8_t>(s[i + 3]);
            out.push_back(((b0 & 0x07) << 18) | ((b1 & 0x3F) << 12) | ((b2 & 0x3F) << 6) | (b3 & 0x3F));
            i += 4;
        } else {
            out.push_back('?');
            ++i;
        }
    }
    return out;
}

bool Localization::Load() {
    m_glyphs.clear();

    if (!LoadImage("loc/font.tga", m_atlas, true)) {
        return false;
    }

    std::string glyphText;
    if (fs::ReadAllText("loc/glyphs.csv", glyphText)) {
        std::istringstream ss(glyphText);
        std::string line;
        while (std::getline(ss, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            size_t c1 = line.find(',');
            if (c1 == std::string::npos) continue;
            size_t c2 = line.find(',', c1 + 1);
            if (c2 == std::string::npos) continue;
            size_t c3 = line.find(',', c2 + 1);
            if (c3 == std::string::npos) continue;

            uint32_t cp = static_cast<uint32_t>(std::strtoul(line.c_str(), nullptr, 10));
            int gx = std::atoi(line.c_str() + c1 + 1);
            int gy = std::atoi(line.c_str() + c2 + 1);
            int adv = std::atoi(line.c_str() + c3 + 1);

            LocGlyph g;
            g.x = gx;
            g.y = gy;
            g.advance = adv;
            g.u0 = static_cast<float>(gx) / static_cast<float>(m_atlas.width);
            g.u1 = static_cast<float>(gx + adv) / static_cast<float>(m_atlas.width);
            g.v0 = static_cast<float>(gy) / static_cast<float>(m_atlas.height);
            g.v1 = static_cast<float>(gy + CellHeight) / static_cast<float>(m_atlas.height);
            m_glyphs[cp] = g;
        }
    }

    return true;
}

const LocGlyph* Localization::GetGlyph(uint32_t cp) const {
    auto it = m_glyphs.find(cp);
    if (it != m_glyphs.end()) return &it->second;
    auto q = m_glyphs.find('?');
    return (q != m_glyphs.end()) ? &q->second : nullptr;
}

std::string Localization::Text(const std::string& english) const {
    static const std::unordered_map<std::string, std::string> kTranslations = {
        {"Port by Bonano", "移植：BONANO"},
        {"OPTIONS", "选项"},
        {"SELECT LEVEL", "选择关卡"},
        {"3D ARSENAL", "3D 军火库"},
        {"Left/Right: Select  |  A: Confirm  |  (-): 16:9 / 4:3", "左右: 选择  |  A: 确认  |  (-):切换16:9 / 4:3"},
        {"SETTINGS", "设置"},
        {"Aspect Ratio", "宽高比"},
        {"Gyro Aiming", "陀螺仪瞄准"},
        {"Gyro Sensitivity", "陀螺仪灵敏度"},
        {"Stick Sensitivity", "摇杆灵敏度"},
        {"Invert Y", "正向Y 轴"},
        {"Sound FX", "音效"},
        {"Menu Music", "菜单音乐"},
        {"Crosshair", "准星"},
        {"Enemy Radar", "敌方雷达"},
        {"16:9 Fullscreen", "16:9 全屏"},
        {"4:3 Classic", "4:3 经典"},
        {"ON", "开"},
        {"OFF", "关"},
        {"Left/Right/A: Change  |  B: Back", "左/右/A：更改 | B：返回"},
        {"PAUSED", "已暂停"},
        {"RESUME", "继续"},
        {"RESTART LEVEL", "重新开始关卡"},
        {"UNLIMITED AMMO (1)", "无限弹药 (1)"},
        {"FULL SHIELD (2)", "满护盾 (2)"},
        {"WIN LEVEL (=)", "通关本关卡(="},
        {"SAVE PROGRESS", "保存进度"},
        {"MAIN MENU", "主菜单"},
        {"MISSION ENDED", "任务结束"},
        {"A: Retry  |  B: Main Menu", "A：重试 | B：主菜单"},
        {"GAME OVER", "游戏结束"},
        {"NEXT LEVEL", "下一关"},
        {"SHIELD", "护盾"},
        {"ENEMY", "敌人"},
        {"AMMO", "弹药"},
        {"Level  {0}", "关卡 {0}"},
        {"FLARES {0}", "照明弹 {0}"},
        {"Left/Right: ±1  |  Up/Down: ±10  |  A: Start  |  B: Back", "左/右：±1 | 上/下：±10 | A：开始 | B：返回"},
        {"L/R: Switch  |  Right Stick: Rotate  |  B: Back", "L/R：切换 | 右摇杆：旋转 | B：返回"},
        {"MBT-70 Main Battle Tank", "MBT-70 主战坦克"},
        {"APC-1 Armored Carrier", "APC-1 装甲输送车"},
        {"APC-2 Armored Carrier", "APC-2 装甲输送车"},
        {"APC-3 Armored Carrier", "APC-3 装甲输送车"},
        {"F-104 Starfighter", "F-104“星”式战斗机"},
        {"B-58 Hustler Bomber", "B-58“盗贼”轰炸机"},
        {"AH-1 Cobra Gunship", "AH-1“眼镜蛇”武装直升机"},
        {"CH-53 Sea Stallion", "CH-53“海种马”直升机"},
        {"C-130 Hercules Transport", "C-130“大力神”运输机"},
    };
    auto it = kTranslations.find(english);
    return (it == kTranslations.end()) ? english : it->second;
}

float Localization::MeasureWidth(const std::string& utf8, float height) const {
    auto cps = DecodeUtf8(utf8);
    int total = 0;
    for (uint32_t cp : cps) {
        if (const LocGlyph* g = GetGlyph(cp)) {
            total += g->advance;
        }
    }
    return static_cast<float>(total) * height / static_cast<float>(CellHeight);
}

} // namespace bh2::assets
