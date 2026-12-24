#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace bh2::assets {

struct Model3db {
    struct Material {
        std::string name;
        float values[20]{};
        uint32_t flags = 0;
        std::string diffuseMap;
        std::string opacityMap;
        std::string reflectionMap;
        float ambR() const { return values[0]; }
        float ambG() const { return values[1]; }
        float ambB() const { return values[2]; }
        float difR() const { return values[3]; }
        float difG() const { return values[4]; }
        float difB() const { return values[5]; }
    };

    struct Group {
        int material = 0;
        std::vector<int> corners;
    };

    struct Node {
        std::string name;
        float offsetX = 0.0f, offsetY = 0.0f, offsetZ = 0.0f;
        std::vector<float> positions;
        std::vector<int> cornerPosition;
        std::vector<float> cornerNormal;
        std::vector<float> cornerUv;
        std::vector<Group> groups;
        std::vector<Node> children;
    };

    std::vector<Material> materials;
    std::vector<Node> roots;

    static bool Parse(const uint8_t* data, size_t size, Model3db& out);
};

} // namespace bh2::assets
