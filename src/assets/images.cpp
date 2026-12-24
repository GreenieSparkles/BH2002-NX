#include "images.hpp"
#include "../platform/fs.hpp"
#include <algorithm>
#include <cctype>
#include <cstring>

namespace bh2::assets {

bool DecodeTga(const uint8_t* d, size_t size, Image& out, bool flipTopDown) {
    if (!d || size < 18) return false;
    int idLen = d[0];
    uint8_t cmapType = d[1];
    int imgType = d[2];
    int cmapLen = d[5] | (d[6] << 8);
    int cmapBits = d[7];
    int w = d[12] | (d[13] << 8);
    int h = d[14] | (d[15] << 8);
    int bpp = d[16];
    int desc = d[17];
    if (w <= 0 || h <= 0) return false;
    if (cmapType != 0 || (imgType != 2 && imgType != 10) || (bpp != 24 && bpp != 32))
        return false;

    size_t pos = static_cast<size_t>(18 + idLen + cmapLen * ((cmapBits + 7) / 8));
    int bytesPerPx = bpp / 8;
    size_t rawSize = static_cast<size_t>(w) * static_cast<size_t>(h) * static_cast<size_t>(bytesPerPx);
    std::vector<uint8_t> raw(rawSize, 0);

    if (imgType == 2) {
        if (pos < size) {
            size_t n = std::min(rawSize, size - pos);
            std::memcpy(raw.data(), d + pos, n);
        }
    } else {
        size_t dst = 0;
        while (dst < rawSize && pos < size) {
            uint8_t hdr = d[pos++];
            int count = (hdr & 0x7F) + 1;
            if (hdr & 0x80) {
                if (pos + bytesPerPx > size) break;
                for (int i = 0; i < count && dst + bytesPerPx <= rawSize; ++i) {
                    for (int j = 0; j < bytesPerPx; ++j) raw[dst++] = d[pos + j];
                }
                pos += bytesPerPx;
            } else {
                size_t bytes = static_cast<size_t>(count) * static_cast<size_t>(bytesPerPx);
                size_t avail = (pos < size) ? (size - pos) : 0;
                size_t n = std::min({bytes, avail, rawSize - dst});
                std::memcpy(raw.data() + dst, d + pos, n);
                dst += n;
                pos += n;
            }
        }
    }

    bool originTopLeft = (desc & 0x20) != 0;
    out.width = w;
    out.height = h;
    out.hasAlpha = (bpp == 32);
    out.rgba.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);

    for (int y = 0; y < h; ++y) {
        int srcY = originTopLeft ? y : (h - 1 - y);
        int dstY = flipTopDown ? y : (h - 1 - y);
        for (int x = 0; x < w; ++x) {
            size_t si = (static_cast<size_t>(srcY) * w + x) * bytesPerPx;
            size_t di = (static_cast<size_t>(dstY) * w + x) * 4;
            out.rgba[di + 0] = raw[si + 2];
            out.rgba[di + 1] = raw[si + 1];
            out.rgba[di + 2] = raw[si + 0];
            out.rgba[di + 3] = (bytesPerPx == 4) ? raw[si + 3] : 255;
        }
    }
    return true;
}

bool DecodePcx(const uint8_t* d, size_t size, Image& out, bool flipTopDown) {
    if (!d || size < 128) return false;
    int x0 = d[4] | (d[5] << 8);
    int y0 = d[6] | (d[7] << 8);
    int x1 = d[8] | (d[9] << 8);
    int y1 = d[10] | (d[11] << 8);
    int planes = d[65];
    int bpl = d[66] | (d[67] << 8);
    int w = x1 - x0 + 1;
    int h = y1 - y0 + 1;
    if (d[3] != 8 || (planes != 1 && planes != 3) || w <= 0 || h <= 0) return false;

    size_t rawSize = static_cast<size_t>(bpl) * planes * h;
    std::vector<uint8_t> raw(rawSize, 0);
    size_t pos = 128, dst = 0;
    while (dst < rawSize && pos < size) {
        uint8_t b = d[pos++];
        if ((b & 0xC0) == 0xC0) {
            int count = b & 0x3F;
            if (pos >= size) break;
            uint8_t val = d[pos++];
            for (int i = 0; i < count && dst < rawSize; ++i) raw[dst++] = val;
        } else {
            raw[dst++] = b;
        }
    }

    out.width = w;
    out.height = h;
    out.hasAlpha = false;
    out.rgba.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);

    if (planes == 3) {
        for (int y = 0; y < h; ++y) {
            int dstY = flipTopDown ? y : (h - 1 - y);
            for (int x = 0; x < w; ++x) {
                size_t si = static_cast<size_t>(y) * bpl * 3 + x;
                size_t di = (static_cast<size_t>(dstY) * w + x) * 4;
                out.rgba[di + 0] = raw[si];
                out.rgba[di + 1] = raw[si + bpl];
                out.rgba[di + 2] = raw[si + 2 * bpl];
                out.rgba[di + 3] = 255;
            }
        }
    } else {
        if (size < 768) return false;
        const uint8_t* pal = d + size - 768;
        for (int y = 0; y < h; ++y) {
            int dstY = flipTopDown ? y : (h - 1 - y);
            for (int x = 0; x < w; ++x) {
                uint8_t idx = raw[static_cast<size_t>(y) * bpl + x];
                size_t di = (static_cast<size_t>(dstY) * w + x) * 4;
                out.rgba[di + 0] = pal[idx * 3 + 0];
                out.rgba[di + 1] = pal[idx * 3 + 1];
                out.rgba[di + 2] = pal[idx * 3 + 2];
                out.rgba[di + 3] = 255;
            }
        }
    }
    return true;
}

bool DecodeRawT24(const uint8_t* data, size_t size, int w, int h, Image& out, bool colorKeyBlack) {
    if (!data || w <= 0 || h <= 0) return false;
    size_t px = static_cast<size_t>(w) * static_cast<size_t>(h);
    if (size < px * 3) return false;
    out.width = w;
    out.height = h;
    out.hasAlpha = colorKeyBlack;
    out.rgba.resize(px * 4);
    for (size_t i = 0; i < px; ++i) {
        uint8_t b = data[i * 3 + 0];
        uint8_t g = data[i * 3 + 1];
        uint8_t r = data[i * 3 + 2];
        out.rgba[i * 4 + 0] = r;
        out.rgba[i * 4 + 1] = g;
        out.rgba[i * 4 + 2] = b;
        out.rgba[i * 4 + 3] = (colorKeyBlack && r == 0 && g == 0 && b == 0) ? 0 : 255;
    }
    return true;
}

bool LoadImage(const std::string& relPath, Image& out, bool flipTopDown) {
    std::vector<uint8_t> bytes;
    if (!fs::ReadAllBytes(relPath, bytes)) return false;
    std::string lower = relPath;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower.size() >= 4 && lower.compare(lower.size() - 4, 4, ".tga") == 0) {
        return DecodeTga(bytes.data(), bytes.size(), out, flipTopDown);
    }
    if (lower.size() >= 4 && lower.compare(lower.size() - 4, 4, ".pcx") == 0) {
        return DecodePcx(bytes.data(), bytes.size(), out, flipTopDown);
    }
    return false;
}

} // namespace bh2::assets
