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
