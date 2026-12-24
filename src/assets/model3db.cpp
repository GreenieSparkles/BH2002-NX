#include "model3db.hpp"
#include <cstring>

namespace bh2::assets {

namespace {
struct Reader {
    const uint8_t* d = nullptr;
    size_t size = 0;
    size_t p = 0;

    bool ok(size_t n) const { return p + n <= size; }
    uint32_t u() {
        if (!ok(4)) return 0;
        uint32_t v = 0;
        std::memcpy(&v, d + p, 4);
        p += 4;
        return v;
    }
    float f() {
        if (!ok(4)) return 0.0f;
        float v = 0.0f;
        std::memcpy(&v, d + p, 4);
        p += 4;
        return v;
    }
    std::string s() {
        size_t start = p;
        while (p < size && d[p] != 0) ++p;
        std::string out(reinterpret_cast<const char*>(d + start), p - start);
        if (p < size) ++p;
        return out;
    }
    void readNode(Model3db::Node& node) {
        node.name = s();
        uint32_t numPos = u();
        uint32_t numCorners = u();
        uint32_t numTris = u();
        float xform[30]{};
        for (int i = 0; i < 30; ++i) xform[i] = f();
        node.offsetX = xform[15];
        node.offsetY = xform[16];
        node.offsetZ = xform[17];

        node.positions.resize(static_cast<size_t>(numPos) * 3);
        for (uint32_t j = 0; j < numPos * 3; ++j) node.positions[j] = f();

        node.cornerPosition.resize(numCorners);
        node.cornerNormal.resize(static_cast<size_t>(numCorners) * 3);
        node.cornerUv.resize(static_cast<size_t>(numCorners) * 2);
        for (uint32_t k = 0; k < numCorners; ++k) {
            node.cornerPosition[k] = static_cast<int>(u());
            node.cornerNormal[k * 3 + 0] = f();
            node.cornerNormal[k * 3 + 1] = f();
            node.cornerNormal[k * 3 + 2] = f();
            node.cornerUv[k * 2 + 0] = f();
            node.cornerUv[k * 2 + 1] = f();
        }

        uint32_t done = 0;
        while (done < numTris && p < size) {
            (void)u();
            uint32_t count = u();
            int mat = static_cast<int>(u());
            Model3db::Group g;
            g.material = mat;
            g.corners.resize(static_cast<size_t>(count) * 3);
            for (size_t l = 0; l < g.corners.size(); ++l) g.corners[l] = static_cast<int>(u());
            node.groups.push_back(std::move(g));
            if (count == 0) break;
            done += count;
        }

        uint32_t numChildren = u();
        node.children.resize(numChildren);
        for (uint32_t m = 0; m < numChildren && p < size; ++m) {
            readNode(node.children[m]);
        }
    }
};
} // namespace

bool Model3db::Parse(const uint8_t* data, size_t size, Model3db& out) {
    out.materials.clear();
    out.roots.clear();
    if (!data || size < 8 || data[0] != '3' || data[1] != 'D' || data[2] != 'B' || data[3] != 'F') {
        return false;
    }
    Reader r{data, size, 4};
    uint32_t numMats = r.u();
    out.materials.reserve(numMats);
    for (uint32_t i = 0; i < numMats && r.p < size; ++i) {
        Material m;
        m.name = r.s();
        for (int j = 0; j < 20; ++j) m.values[j] = r.f();
        if (r.p >= 8) {
            std::memcpy(&m.flags, data + (r.p - 8), 4);
        }
        if (r.p < size) r.p++;
        for (int k = 1; k < 16; ++k) {
            if (m.flags & (1u << k)) {
                (void)r.f();
                std::string tex = r.s();
                if (k == 1) m.diffuseMap = tex;
                else if (k == 6) m.opacityMap = tex;
                else if (k == 9) m.reflectionMap = tex;
            }
        }
        out.materials.push_back(std::move(m));
    }
    (void)r.s();
    for (int l = 0; l < 25; ++l) (void)r.f();
    uint32_t numRoots = r.u();
    out.roots.resize(numRoots);
    for (uint32_t m = 0; m < numRoots && r.p < size; ++m) {
        r.readNode(out.roots[m]);
    }
    return true;
}

} // namespace bh2::assets
