#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace bh2::assets {

struct Image {
    int width = 0;
    int height = 0;
    bool hasAlpha = false;
    std::vector<uint8_t> rgba; // width * height * 4, top-down for GLES upload (or bottom-up as noted)
};

// Decode TGA (24/32-bit, uncompressed or RLE) -> RGBA8 bottom-up matching Bh2Images.Tga
bool DecodeTga(const uint8_t* data, size_t size, Image& out, bool flipTopDown = false);

// Decode PCX (8-bit paletted or 24-bit 3-plane) -> RGBA8
bool DecodePcx(const uint8_t* data, size_t size, Image& out, bool flipTopDown = false);

// Decode 24-bit raw RGB (.t24 / .r24) -> RGBA8
bool DecodeRawT24(const uint8_t* data, size_t size, int w, int h, Image& out, bool colorKeyBlack = false);

// Load an image file by extension (.tga / .pcx) relative to data root.
bool LoadImage(const std::string& relPath, Image& out, bool flipTopDown = false);

} // namespace bh2::assets
