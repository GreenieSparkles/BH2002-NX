#pragma once
#include "../assets/images.hpp"
#include "../assets/loc.hpp"
#include "../assets/model3db.hpp"
#include "../core/bh2_types.hpp"
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace bh2::core { class Bh2Engine; }

namespace bh2::render {

class GlesRenderer {
public:
    bool Init();
    void Shutdown();

    void BindEngine(bh2::core::Bh2Engine& engine);
    void SetLocalization(const bh2::assets::Localization* loc);

    // Begin/End frame on the 1280x720 Switch display
    void BeginFrame(int screenW = 1280, int screenH = 720);
    void RenderGame(bh2::core::Bh2Engine& engine,
                    bool widescreen,
                    bool showCrosshair,
                    bool filterDistantSoldiers,
                    bool showRadar = true,
                    float timeSec = 0.0f,
                    int screenW = 1280,
                    int screenH = 720);

    // 2D UI helpers (in current 2D virtual coordinates; default 1280x720)
    void DrawRect(float x, float y, float w, float h, float r, float g, float b, float a);
    void DrawTexture(uint32_t texId, float x, float y, float w, float h,
                     float u0 = 0.0f, float v0 = 0.0f, float u1 = 1.0f, float v1 = 1.0f,
                     float r = 1.0f, float g = 1.0f, float b = 1.0f, float a = 1.0f);
    void DrawText(const std::string& utf8, float x, float y, float height,
                  float r = 1.0f, float g = 1.0f, float b = 1.0f, float a = 1.0f,
                  bool centered = false, bool shadow = true);
    void DrawModel3db(const bh2::assets::Model3db& model,
                      const std::unordered_map<std::string, uint32_t>& texMap,
                      float cx, float cy, float scale, float yawRad, float pitchRad);

    // Upload/cache an RGBA8 image as a GLESv2 texture.
    uint32_t CreateTexture(const bh2::assets::Image& img, bool linearFilter = true, bool clamp = true);
    uint32_t LoadTextureFile(const std::string& relPath, bool linearFilter = true, bool opaque = false);
    void DestroyTexture(uint32_t texId);

    void EndFrame();

private:
    struct CachedTex {
        uint32_t glId = 0;
        int w = 0;
        int h = 0;
        bool hasMipmaps = false;
    };

    uint32_t m_prog3d = 0;
    uint32_t m_prog2d = 0;
    uint32_t m_whiteTex = 0;
    uint32_t m_fontTex = 0;

    // Uniform locations for 3D shader
    int m_uMvp = -1;
    int m_uModel = -1;
    int m_uTex = -1;
    int m_uBaseColor = -1;
    int m_uUseTex = -1;
    int m_uUseLight = -1;
    int m_uColorKey = -1;
    int m_uAmbient = -1;
    int m_uLightPos = -1;
    int m_uLightDir = -1;
    int m_uLightParams = -1;
    int m_uLightMask = -1;

    // Uniform locations for 2D shader
    int m_u2dProj = -1;
    int m_u2dTex = -1;
    float m_2dW = 1280.0f;
    float m_2dH = 720.0f;

    // Scratch vertex buffers
    std::vector<float> m_verts3d; // x,y,z, nx,ny,nz, u,v, r,g,b,a (12 floats)
    std::vector<float> m_verts2d; // x,y, u,v, r,g,b,a (8 floats)

    std::unordered_map<int, CachedTex> m_surfaceTex;
    std::unordered_map<std::string, uint32_t> m_fileTexCache;
    const bh2::assets::Localization* m_loc = nullptr;
    bh2::core::Bh2Engine* m_boundEngine = nullptr;

    void ApplyBlendMode(int mode);
    uint32_t EnsureSurfaceTexture(bh2::core::Bh2Engine& engine, int surfaceId, bool linearFilter, bool clampWrap = true);
    void EmitObjectGeometry(bh2::core::Bh2Engine& engine, const bh2::core::Bh2Draw& draw,
                            const float* proj, bool filterDistant);
    void EmitSortedPolys(bh2::core::Bh2Engine& engine, const float* proj, bool filterDistant);
    void DrawHud(bh2::core::Bh2Engine& engine);
    void DrawRadar(bh2::core::Bh2Engine& engine, float timeSec);
    void Flush3d(int drawMode, bool zEnable, bool zWrite, int colorKeyMode, uint32_t tex, bool useTex, int lightMode);
    void Flush2d(uint32_t tex);
};

} // namespace bh2::render
