#pragma once
#include "images.hpp"
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace bh2::assets {

struct LocGlyph {
    int x = 0;
    int y = 0;
    int advance = 0;
    float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f;
};

class Localization {
public:
    static constexpr int CellHeight = 36;

    bool Load();

    std::string Text(const std::string& english) const { return english; }

    const LocGlyph* GetGlyph(uint32_t cp) const;
    float MeasureWidth(const std::string& utf8, float height) const;
    static std::vector<uint32_t> DecodeUtf8(const std::string& s);

    const Image& Atlas() const { return m_atlas; }

private:
    Image m_atlas;
    std::unordered_map<uint32_t, LocGlyph> m_glyphs;
};

} // namespace bh2::assets
