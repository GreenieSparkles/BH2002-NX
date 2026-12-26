#include "gles_renderer.hpp"
#include "../core/bh2_engine.hpp"
#include <GLES2/gl2.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace bh2::render {

static const char* kVert3d = R"(
attribute vec3 aPos;
attribute vec3 aNrm;
attribute vec2 aUv;
attribute vec4 aCol;

uniform mat4 uMvp;
uniform mat4 uModel;
uniform int uUseLight;
uniform vec3 uAmbient;
uniform vec4 uLightPos[8];
uniform vec4 uLightDir[8];
uniform vec4 uLightParams[8];
uniform float uLightMask[8];

varying vec2 vUv;
varying vec4 vCol;

void main() {
    vec4 wp = uModel * vec4(aPos, 1.0);
    gl_Position = uMvp * vec4(aPos, 1.0);
    vUv = aUv;

    if (uUseLight == 1) {
        vec3 n = mat3(uModel) * aNrm;
        float nlen = length(n);
        vec3 wn = (nlen > 0.0001) ? (n / nlen) : vec3(0.0, 1.0, 0.0);
        vec3 lit = uAmbient;
        for (int i = 0; i < 8; i++) {
            if (uLightMask[i] < 0.5) continue;
            float ltype = uLightParams[i].x;
            float bright = uLightParams[i].y;
            float falloff = uLightParams[i].z;
            if (ltype < 0.5) continue;
            if (ltype < 1.5) {
                vec3 ldir = uLightDir[i].xyz;
                float dlen = length(ldir);
                if (dlen > 0.0001) {
                    // Geometry.3D LightDistant vector (-1, 2, 1) points TOWARD the sun (+Y up)
                    float d = max(0.0, dot(wn, ldir / dlen));
                    lit += vec3(d * bright);
                }
            } else {
                vec3 toL = uLightPos[i].xyz - wp.xyz;
                float dist = length(toL);
                vec3 ld = (dist > 0.0001) ? (toL / dist) : vec3(0.0, 1.0, 0.0);
                float att = clamp(1.0 - dist * falloff, 0.0, 1.0);
                float d = max(0.0, dot(wn, ld));
                if (ltype > 2.5) {
                    vec3 sdir = uLightDir[i].xyz;
                    float slen = length(sdir);
                    if (slen > 0.0001) {
                        float c = dot(-ld, sdir / slen);
                        att *= clamp((c - uLightParams[i].w) * 4.0, 0.0, 1.0);
                    }
                }
                lit += vec3(d * bright * att);
            }
        }
        vCol = vec4(clamp(aCol.rgb * lit, 0.0, 1.0), aCol.a);
    } else if (uUseLight == 2) {
        // Reflected (player guns, brass shells): spherical environment reflection from view-space normal
        vec3 n = mat3(uModel) * aNrm;
        float nlen = length(n);
        vec3 wn = (nlen > 0.0001) ? (n / nlen) : vec3(0.0, 1.0, 0.0);
        vUv = vec2(wn.x * 0.5 + 0.5, 0.5 - wn.y * 0.5);
        float rb = (uAmbient.x > 0.25) ? 1.0 : 0.60;
        vCol = vec4(aCol.rgb * rb, aCol.a);
    } else {
        vCol = aCol;
    }
}
)";

static const char* kFrag3d = R"(
precision mediump float;
uniform sampler2D uTex;
uniform vec4 uBaseColor;
uniform int uUseTex;
uniform int uColorKey;

varying vec2 vUv;
varying vec4 vCol;

void main() {
    vec4 c = uBaseColor * vCol;
    if (uUseTex != 0) {
        vec4 t = texture2D(uTex, vUv);
        if (uColorKey == 1 && t.a < 0.45) discard;
        if (uColorKey == 2 && t.a < 0.04) discard;
        c *= t;
    }
    gl_FragColor = c;
}
)";

static const char* kVert2d = R"(
attribute vec2 aPos;
attribute vec2 aUv;
attribute vec4 aCol;
uniform mat4 uProj;
varying vec2 vUv;
varying vec4 vCol;
void main() {
    gl_Position = uProj * vec4(aPos, 0.0, 1.0);
    vUv = aUv;
    vCol = aCol;
}
)";

static const char* kFrag2d = R"(
precision mediump float;
uniform sampler2D uTex;
varying vec2 vUv;
varying vec4 vCol;
void main() {
    vec4 c = texture2D(uTex, vUv) * vCol;
    if (c.a < 0.01) discard;
    gl_FragColor = c;
}
)";

static uint32_t CompileShader(GLenum type, const char* src) {
    uint32_t s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512]{};
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        std::printf("[GLES] Shader error: %s\n", log);
    }
    return s;
}

static uint32_t LinkProgram(const char* vs, const char* fs, bool is3d) {
    uint32_t v = CompileShader(GL_VERTEX_SHADER, vs);
    uint32_t f = CompileShader(GL_FRAGMENT_SHADER, fs);
    uint32_t p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    if (is3d) {
        glBindAttribLocation(p, 0, "aPos");
        glBindAttribLocation(p, 1, "aNrm");
        glBindAttribLocation(p, 2, "aUv");
        glBindAttribLocation(p, 3, "aCol");
    } else {
        glBindAttribLocation(p, 0, "aPos");
        glBindAttribLocation(p, 1, "aUv");
        glBindAttribLocation(p, 2, "aCol");
    }
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    return p;
}

static void MatMul4(const float* a, const float* b, float* out) {
    for (int c = 0; c < 4; ++c) {
        for (int r = 0; r < 4; ++r) {
            out[c * 4 + r] =
                a[0 * 4 + r] * b[c * 4 + 0] +
                a[1 * 4 + r] * b[c * 4 + 1] +
                a[2 * 4 + r] * b[c * 4 + 2] +
                a[3 * 4 + r] * b[c * 4 + 3];
        }
    }
}

static void MakeOrtho(float l, float r, float b, float t, float n, float f, float* m) {
    std::memset(m, 0, 16 * sizeof(float));
    m[0] = 2.0f / (r - l);
    m[5] = 2.0f / (t - b);
    m[10] = -2.0f / (f - n);
    m[12] = -(r + l) / (r - l);
    m[13] = -(t + b) / (t - b);
    m[14] = -(f + n) / (f - n);
    m[15] = 1.0f;
}

static void MakeProj(float w, float h, float* m) {
    const float nearZ = 10.0f;
    const float farZ = 64000.0f;
    std::memset(m, 0, 16 * sizeof(float));
    m[0] = 2.0f;
    m[5] = w / (h * 0.5f);
    m[10] = -(farZ + nearZ) / (farZ - nearZ);
    m[11] = -1.0f;
    m[14] = -2.0f * farZ * nearZ / (farZ - nearZ);
}

static void MakeIdentity(float* m) {
    std::memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

bool GlesRenderer::Init() {
    m_prog3d = LinkProgram(kVert3d, kFrag3d, true);
    m_prog2d = LinkProgram(kVert2d, kFrag2d, false);

    m_uMvp = glGetUniformLocation(m_prog3d, "uMvp");
    m_uModel = glGetUniformLocation(m_prog3d, "uModel");
    m_uTex = glGetUniformLocation(m_prog3d, "uTex");
    m_uBaseColor = glGetUniformLocation(m_prog3d, "uBaseColor");
    m_uUseTex = glGetUniformLocation(m_prog3d, "uUseTex");
    m_uUseLight = glGetUniformLocation(m_prog3d, "uUseLight");
    m_uColorKey = glGetUniformLocation(m_prog3d, "uColorKey");
    m_uAmbient = glGetUniformLocation(m_prog3d, "uAmbient");
    m_uLightPos = glGetUniformLocation(m_prog3d, "uLightPos");
    m_uLightDir = glGetUniformLocation(m_prog3d, "uLightDir");
    m_uLightParams = glGetUniformLocation(m_prog3d, "uLightParams");
    m_uLightMask = glGetUniformLocation(m_prog3d, "uLightMask");

    m_u2dProj = glGetUniformLocation(m_prog2d, "uProj");
    m_u2dTex = glGetUniformLocation(m_prog2d, "uTex");

    uint8_t whitePx[4] = {255, 255, 255, 255};
    glGenTextures(1, &m_whiteTex);
    glBindTexture(GL_TEXTURE_2D, m_whiteTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, whitePx);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    m_verts3d.reserve(8192 * 12);
    m_verts2d.reserve(2048 * 8);
    return true;
}

void GlesRenderer::Shutdown() {
    for (auto& kv : m_surfaceTex) {
        if (kv.second.glId && kv.second.glId != m_whiteTex) glDeleteTextures(1, &kv.second.glId);
    }
    m_surfaceTex.clear();
    for (auto& kv : m_fileTexCache) {
        if (kv.second) glDeleteTextures(1, &kv.second);
    }
    m_fileTexCache.clear();
    if (m_fontTex) { glDeleteTextures(1, &m_fontTex); m_fontTex = 0; }
    if (m_whiteTex) { glDeleteTextures(1, &m_whiteTex); m_whiteTex = 0; }
    if (m_prog3d) { glDeleteProgram(m_prog3d); m_prog3d = 0; }
    if (m_prog2d) { glDeleteProgram(m_prog2d); m_prog2d = 0; }
}

void GlesRenderer::SetLocalization(const bh2::assets::Localization* loc) {
    m_loc = loc;
    if (m_fontTex) { glDeleteTextures(1, &m_fontTex); m_fontTex = 0; }
    if (loc && loc->Atlas().width > 0 && loc->Atlas().height > 0) {
        m_fontTex = CreateTexture(loc->Atlas(), true, true);
    }
}

void GlesRenderer::BindEngine(bh2::core::Bh2Engine& engine) {
    if (m_boundEngine != &engine) {
        for (auto& kv : m_surfaceTex) {
            if (kv.second.glId && kv.second.glId != m_whiteTex) glDeleteTextures(1, &kv.second.glId);
        }
        m_surfaceTex.clear();
        m_boundEngine = &engine;
    }
}

uint32_t GlesRenderer::CreateTexture(const bh2::assets::Image& img, bool linearFilter, bool clamp) {
    if (img.width <= 0 || img.height <= 0 || img.rgba.empty()) return 0;
    uint32_t tid = 0;
    glGenTextures(1, &tid);
    glBindTexture(GL_TEXTURE_2D, tid);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img.width, img.height, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, img.rgba.data());
    GLint filt = linearFilter ? GL_LINEAR : GL_NEAREST;
    GLint wrap = clamp ? GL_CLAMP_TO_EDGE : GL_REPEAT;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filt);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filt);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    return tid;
}

uint32_t GlesRenderer::LoadTextureFile(const std::string& relPath, bool linearFilter, bool opaque) {
    std::string key = opaque ? (relPath + "|opaque") : relPath;
    auto it = m_fileTexCache.find(key);
    if (it != m_fileTexCache.end()) return it->second;
    bh2::assets::Image img;
    if (!bh2::assets::LoadImage(relPath, img, true)) {
        m_fileTexCache[key] = 0;
        return 0;
    }
    if (opaque) {
        for (size_t i = 3; i < img.rgba.size(); i += 4) {
            img.rgba[i] = 255;
        }
    }
    uint32_t tid = CreateTexture(img, linearFilter, true);
    m_fileTexCache[key] = tid;
    return tid;
}

void GlesRenderer::DestroyTexture(uint32_t texId) {
    if (texId) glDeleteTextures(1, &texId);
}

void GlesRenderer::BeginFrame(int screenW, int screenH) {
    m_2dW = 1280.0f;
    m_2dH = 720.0f;
    glViewport(0, 0, screenW, screenH);
    glDepthMask(GL_TRUE);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void GlesRenderer::EndFrame() {
    // Swapped by EGL in main_switch.cpp
}

void GlesRenderer::ApplyBlendMode(int mode) {
    switch (mode) {
        case 2:
            glEnable(GL_BLEND);
            glBlendFunc(GL_ZERO, GL_ONE_MINUS_SRC_COLOR);
            break;
        case 3:
            glEnable(GL_BLEND);
            glBlendFunc(GL_ZERO, GL_SRC_COLOR);
            break;
        case 5:
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_COLOR);
            break;
        default:
            glDisable(GL_BLEND);
            break;
    }
}

uint32_t GlesRenderer::EnsureSurfaceTexture(bh2::core::Bh2Engine& engine, int surfaceId, bool linearFilter, bool clampWrap) {
    if (surfaceId <= 0) return m_whiteTex;
    auto it = m_surfaceTex.find(surfaceId);
    if (it != m_surfaceTex.end()) {
        uint32_t tid = it->second.glId;
        if (tid != m_whiteTex) {
            glBindTexture(GL_TEXTURE_2D, tid);
            GLint minFilt = linearFilter ? (it->second.hasMipmaps ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR) : GL_NEAREST;
            GLint magFilt = linearFilter ? GL_LINEAR : GL_NEAREST;
            GLint wrap = clampWrap ? GL_CLAMP_TO_EDGE : GL_REPEAT;
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minFilt);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, magFilt);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
        }
        return tid;
    }

    bh2::core::Bh2Surface* surf = engine.GetSurface(surfaceId);
    if (!surf || surf->Width <= 0 || surf->Height <= 0 || surf->Texels.empty()) {
        m_surfaceTex[surfaceId] = {m_whiteTex, 1, 1, false};
        return m_whiteTex;
    }

    int w = surf->Width;
    int h = surf->Height;
    std::vector<uint8_t> rgba(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
    std::vector<uint8_t> valid(static_cast<size_t>(w) * static_cast<size_t>(h), 0);
    for (int i = 0; i < w * h; ++i) {
        uint16_t p = surf->Texels[i]; // RGB565
        uint8_t r = static_cast<uint8_t>(((p >> 11) & 0x1F) * 255 / 31);
        uint8_t g = static_cast<uint8_t>(((p >> 5) & 0x3F) * 255 / 63);
        uint8_t b = static_cast<uint8_t>((p & 0x1F) * 255 / 31);
        uint8_t a = (surf->ColorKey && p == 0) ? 0 : 255;
        rgba[i * 4 + 0] = r;
        rgba[i * 4 + 1] = g;
        rgba[i * 4 + 2] = b;
        rgba[i * 4 + 3] = a;
        if (a > 0) valid[i] = 1;
    }

    // RGB color-bleed (alpha dilation) on color-keyed textures: prevents black halo/fringe under linear + mipmap filtering!
    if (surf->ColorKey) {
        std::vector<uint8_t> nextRgba = rgba;
        std::vector<uint8_t> nextValid = valid;
        for (int pass = 0; pass < 3; ++pass) {
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    int idx = y * w + x;
                    if (valid[idx]) continue;
                    int sr = 0, sg = 0, sb = 0, cnt = 0;
                    for (int dy = -1; dy <= 1; ++dy) {
                        int ny = y + dy;
                        if (ny < 0 || ny >= h) continue;
                        for (int dx = -1; dx <= 1; ++dx) {
                            int nx = x + dx;
                            if (nx < 0 || nx >= w) continue;
                            int nidx = ny * w + nx;
                            if (valid[nidx]) {
                                sr += rgba[nidx * 4 + 0];
                                sg += rgba[nidx * 4 + 1];
                                sb += rgba[nidx * 4 + 2];
                                ++cnt;
                            }
                        }
                    }
                    if (cnt > 0) {
                        nextRgba[idx * 4 + 0] = static_cast<uint8_t>(sr / cnt);
                        nextRgba[idx * 4 + 1] = static_cast<uint8_t>(sg / cnt);
                        nextRgba[idx * 4 + 2] = static_cast<uint8_t>(sb / cnt);
                        nextValid[idx] = 1;
                    }
                }
            }
            rgba.swap(nextRgba);
            valid.swap(nextValid);
        }
    }

    bool isPot = (w > 0 && h > 0 && (w & (w - 1)) == 0 && (h & (h - 1)) == 0);
    uint32_t tid = 0;
    glGenTextures(1, &tid);
    glBindTexture(GL_TEXTURE_2D, tid);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    if (isPot) {
        glGenerateMipmap(GL_TEXTURE_2D);
    }
    GLint minFilt = linearFilter ? (isPot ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR) : GL_NEAREST;
    GLint magFilt = linearFilter ? GL_LINEAR : GL_NEAREST;
    GLint wrap = clampWrap ? GL_CLAMP_TO_EDGE : GL_REPEAT;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minFilt);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, magFilt);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    m_surfaceTex[surfaceId] = {tid, w, h, isPot};
    return tid;
}

void GlesRenderer::Flush3d(int drawMode, bool zEnable, bool zWrite, int colorKeyMode,
                           uint32_t tex, bool useTex, int lightMode) {
    if (m_verts3d.empty()) return;
    if (zEnable) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    glDepthMask((zEnable && zWrite) ? GL_TRUE : GL_FALSE);
    ApplyBlendMode(drawMode);
    // Smooth anti-aliased alpha edges for sorted color-keyed sprites (soldiers, bushes, trees, rocks)
    if (colorKeyMode == 2 && drawMode != 2 && drawMode != 3 && drawMode != 5) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, useTex ? tex : m_whiteTex);
    glUniform1i(m_uTex, 0);
    glUniform1i(m_uUseTex, useTex ? 1 : 0);
    glUniform1i(m_uUseLight, lightMode);
    glUniform1i(m_uColorKey, colorKeyMode);

    const GLsizei stride = 12 * sizeof(float);
    const float* p = m_verts3d.data();
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, p + 0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, p + 3);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, p + 6);
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, stride, p + 8);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(m_verts3d.size() / 12));
    m_verts3d.clear();
}

void GlesRenderer::EmitObjectGeometry(bh2::core::Bh2Engine& engine, const bh2::core::Bh2Draw& d,
                                      const float* proj, bool filterDistant) {
    if (d.Polys <= 0 || d.Start < 0) return;

    const auto& mem = engine.mem;
    const float cr = static_cast<float>((d.State.Color >> 16) & 0xFF) / 255.0f;
    const float cg = static_cast<float>((d.State.Color >> 8) & 0xFF) / 255.0f;
    const float cb = static_cast<float>(d.State.Color & 0xFF) / 255.0f;

    float model[16];
    MakeIdentity(model);
    model[0] = d.m1; model[4] = d.m4; model[8]  = d.m7; model[12] = d.m10;
    model[1] = d.m2; model[5] = d.m5; model[9]  = d.m8; model[13] = d.m11;
    model[2] = d.m3; model[6] = d.m6; model[10] = d.m9; model[14] = d.m12;

    float mvp[16];
    MatMul4(proj, model, mvp);
    glUniformMatrix4fv(m_uModel, 1, GL_FALSE, model);
    glUniformMatrix4fv(m_uMvp, 1, GL_FALSE, mvp);

    bool useTex = (d.State.Mode != 0);
    int lightMode = 0;
    if (d.Class == bh2::core::Bh2PolyClass::SmoothL ||
        d.Class == bh2::core::Bh2PolyClass::TexturedL) {
        lightMode = 1;
    } else if (d.Class == bh2::core::Bh2PolyClass::Reflected) {
        lightMode = 2;
    }
    bool useLight = (lightMode != 0);

    if (lightMode == 1) {
        float lmask[8];
        for (int i = 0; i < 8; ++i) {
            lmask[i] = ((d.LightMask & (1 << i)) != 0) ? 1.0f : 0.0f;
        }
        glUniform1fv(m_uLightMask, 8, lmask);
    }

    bh2::core::Bh2Surface* surf = useTex ? engine.GetSurface(d.State.Surface) : nullptr;
    bool colorKey = d.State.ColorKeyEnable && surf != nullptr && surf->ColorKey;
    bool uvRepeats = false;

    int num = d.Start;
    const int maxW = static_cast<int>(mem.size());
    for (int poly = 0; poly < d.Polys && num >= 0 && num < maxW; ++poly) {
        int i2 = mem[num].i;
        int sides = i2 & 0xFF;
        int stride = (i2 >> 8) & 0xFF;
        if (stride == 0) break;

        if ((i2 & 0x40000000) == 0 && sides >= 3 && sides <= 32 && (num + stride) <= maxW) {
            int posBase = num + 1;
            int attrBase = num + 1 + sides * 3;

            auto pushVert = [&](int j) {
                float x = mem[posBase + j * 3 + 0].f;
                float y = mem[posBase + j * 3 + 1].f;
                float z = mem[posBase + j * 3 + 2].f;
                float nx = 0.0f, ny = 1.0f, nz = 0.0f;
                float u = 0.0f, v = 0.0f;
                float shade = 1.0f;

                switch (d.Class) {
                    case bh2::core::Bh2PolyClass::Smooth:
                        shade = std::clamp(mem[attrBase + j].f, 0.0f, 1.0f);
                        break;
                    case bh2::core::Bh2PolyClass::SmoothL:
                    case bh2::core::Bh2PolyClass::Reflected:
                        nx = mem[attrBase + j * 3 + 0].f;
                        ny = mem[attrBase + j * 3 + 1].f;
                        nz = mem[attrBase + j * 3 + 2].f;
                        break;
                    case bh2::core::Bh2PolyClass::Textured:
                        shade = std::clamp(mem[attrBase + j * 3 + 0].f, 0.0f, 1.0f);
                        u = mem[attrBase + j * 3 + 1].f;
                        v = mem[attrBase + j * 3 + 2].f;
                        break;
                    case bh2::core::Bh2PolyClass::TexturedL:
                        nx = mem[attrBase + j * 5 + 0].f;
                        ny = mem[attrBase + j * 5 + 1].f;
                        nz = mem[attrBase + j * 5 + 2].f;
                        u = mem[attrBase + j * 5 + 3].f;
                        v = mem[attrBase + j * 5 + 4].f;
                        break;
                }
                if (u < -0.02f || u > 1.02f || v < -0.02f || v > 1.02f) uvRepeats = true;
                float vr = useLight ? cr : (cr * shade);
                float vg = useLight ? cg : (cg * shade);
                float vb = useLight ? cb : (cb * shade);
                m_verts3d.insert(m_verts3d.end(), {x, y, z, nx, ny, nz, u, v, vr, vg, vb, 1.0f});
            };

            for (int k = 0; k < sides - 2; ++k) {
                pushVert(0);
                pushVert(k + 1);
                pushVert(k + 2);
            }
        }
        num += stride;
    }

    (void)filterDistant;
    uint32_t tex = useTex ? EnsureSurfaceTexture(engine, d.State.Surface, true, !uvRepeats) : m_whiteTex;
    Flush3d(d.State.Mode, d.State.ZEnable, d.State.ZWrite, colorKey ? 1 : 0, tex, useTex, lightMode);
}

void GlesRenderer::EmitSortedPolys(bh2::core::Bh2Engine& engine, const float* proj, bool filterDistant) {
    const auto& rl = engine.RenderList;
    if (rl.Sorted.empty()) return;
    (void)filterDistant;

    float ident[16];
    MakeIdentity(ident);
    glUniformMatrix4fv(m_uModel, 1, GL_FALSE, ident);
    glUniformMatrix4fv(m_uMvp, 1, GL_FALSE, proj);

    for (const auto& sp : rl.Sorted) {
        if (sp.Sides < 3) continue;
        int vStart = sp.VertexStart;
        if (vStart < 0 || (vStart + sp.Sides) * 6 > static_cast<int>(rl.SortedVertices.size())) continue;

        bool useTex = (sp.State.Mode != 0);
        bh2::core::Bh2Surface* surf = useTex ? engine.GetSurface(sp.State.Surface) : nullptr;
        bool colorKey = sp.State.ColorKeyEnable && surf != nullptr && surf->ColorKey;
        bool uvRepeats = false;

        auto pushSv = [&](int i) {
            int off = (vStart + i) * 6;
            float x = rl.SortedVertices[off + 0];
            float y = rl.SortedVertices[off + 1];
            float z = rl.SortedVertices[off + 2];
            float shade = std::clamp(rl.SortedVertices[off + 3], 0.0f, 1.0f);
            float u = rl.SortedVertices[off + 4];
            float v = rl.SortedVertices[off + 5];
            if (u < -0.02f || u > 1.02f || v < -0.02f || v > 1.02f) uvRepeats = true;
            m_verts3d.insert(m_verts3d.end(), {x, y, z, 0.0f, 1.0f, 0.0f, u, v, shade, shade, shade, 1.0f});
        };

        for (int k = 0; k < sp.Sides - 2; ++k) {
            pushSv(0);
            pushSv(k + 1);
            pushSv(k + 2);
        }
        uint32_t tex = useTex ? EnsureSurfaceTexture(engine, sp.State.Surface, true, !uvRepeats) : m_whiteTex;
        Flush3d(sp.State.Mode, sp.State.ZEnable, sp.State.ZWrite, colorKey ? 2 : 0, tex, useTex, 0);
    }
}

void GlesRenderer::DrawHud(bh2::core::Bh2Engine& engine) {
    m_2dW = static_cast<float>(engine.windowsize > 0 ? engine.windowsize : 640);
    m_2dH = static_cast<float>(engine.windowheight > 0 ? engine.windowheight : 480);

    uint32_t iconTex = 0;
    if (engine.Texture[19].txtrsurf > 0) {
        iconTex = EnsureSurfaceTexture(engine, engine.Texture[19].txtrsurf, false);
    }

    auto formatHudText = [&](const std::string& raw) -> std::string {
        if (!m_loc) return raw;
        if (raw == "SHIELD" || raw == "ENEMY" || raw == "AMMO") {
            return m_loc->Text(raw);
        }
        if (raw.rfind("Level  ", 0) == 0) {
            std::string num = raw.substr(7);
            std::string tmpl = m_loc->Text("Level  {0}");
            size_t pos = tmpl.find("{0}");
            if (pos != std::string::npos) return tmpl.substr(0, pos) + num + tmpl.substr(pos + 3);
            return tmpl + " " + num;
        }
        if (raw.rfind("FLARES ", 0) == 0) {
            std::string num = raw.substr(7);
            std::string tmpl = m_loc->Text("FLARES {0}");
            size_t pos = tmpl.find("{0}");
            if (pos != std::string::npos) return tmpl.substr(0, pos) + num + tmpl.substr(pos + 3);
            return tmpl + " " + num;
        }
        return raw;
    };

    for (const auto& item : engine.Hud) {
        // Windows COLORREF is 0x00BBGGRR for Text, while Rect passes 0xRRGGBB
        if (item.Kind == bh2::core::Bh2HudKind::Rect) {
            float cr = static_cast<float>((item.Color >> 16) & 0xFF) / 255.0f;
            float cg = static_cast<float>((item.Color >> 8) & 0xFF) / 255.0f;
            float cb = static_cast<float>(item.Color & 0xFF) / 255.0f;
            DrawRect(item.X, item.Y, item.W, item.H, cr, cg, cb, 0.9f);
        } else if (item.Kind == bh2::core::Bh2HudKind::Icon) {
            bool isBanner = (item.U0 == 0.0f && item.V0 >= (63.5f / 127.0f));
            if (isBanner && m_loc) {
                bool gameOver = (item.V0 >= (95.5f / 127.0f));
                std::string label = m_loc->Text(gameOver ? "GAME OVER" : "NEXT LEVEL");
                float h = gameOver ? 38.0f : 26.0f;
                float cx = item.X + item.W * 0.5f;
                float cy = item.Y + (item.H - h) * 0.5f;
                DrawText(label, cx, cy, h, 1.0f, gameOver ? 0.25f : 0.92f, gameOver ? 0.2f : 0.35f, 1.0f, true, true);
            } else if (iconTex) {
                DrawTexture(iconTex, item.X, item.Y, item.W, item.H,
                            item.U0, item.V0, item.U1, item.V1, 1.0f, 1.0f, 1.0f, 1.0f);
            }
        } else if (item.Kind == bh2::core::Bh2HudKind::Text && !item.Text.empty()) {
            bool isLevel = (item.Text.rfind("Level  ", 0) == 0);
            float cr = isLevel ? 1.0f : (static_cast<float>(item.Color & 0xFF) / 255.0f);
            float cg = isLevel ? (245.0f / 255.0f) : (static_cast<float>((item.Color >> 8) & 0xFF) / 255.0f);
            float cb = isLevel ? (191.0f / 255.0f) : (static_cast<float>((item.Color >> 16) & 0xFF) / 255.0f);
            std::string localized = formatHudText(item.Text);
            float tx = isLevel ? (m_2dW * 0.5f) : item.X;
            DrawText(localized, tx, item.Y, 13.5f, cr, cg, cb, 1.0f, isLevel, true);
        }
    }

    m_2dW = 1280.0f;
    m_2dH = 720.0f;
}

void GlesRenderer::DrawRadar(bh2::core::Bh2Engine& engine, float timeSec) {
    m_2dW = 1280.0f;
    m_2dH = 720.0f;

    const float cx = 1174.0f;
    const float cy = 152.0f;
    const float R  = 78.0f;
    constexpr float kPi = 3.14159265f;

    auto pushTri = [&](float x1, float y1, float x2, float y2, float x3, float y3,
                       float r, float g, float b, float a) {
        m_verts2d.insert(m_verts2d.end(), {
            x1, y1, 0, 0, r, g, b, a,
            x2, y2, 0, 0, r, g, b, a,
            x3, y3, 0, 0, r, g, b, a,
        });
    };
    auto pushDisc = [&](float x, float y, float rad, int segs, float r, float g, float b, float a) {
        for (int i = 0; i < segs; ++i) {
            float a0 = (2.0f * kPi * i) / segs;
            float a1 = (2.0f * kPi * (i + 1)) / segs;
            pushTri(x, y,
                    x + std::cos(a0) * rad, y + std::sin(a0) * rad,
                    x + std::cos(a1) * rad, y + std::sin(a1) * rad,
                    r, g, b, a);
        }
    };
    auto pushRing = [&](float x, float y, float rIn, float rOut, int segs, float r, float g, float b, float a) {
        for (int i = 0; i < segs; ++i) {
            float a0 = (2.0f * kPi * i) / segs;
            float a1 = (2.0f * kPi * (i + 1)) / segs;
            float c0 = std::cos(a0), s0 = std::sin(a0);
            float c1 = std::cos(a1), s1 = std::sin(a1);
            pushTri(x + c0 * rIn,  y + s0 * rIn,
                    x + c0 * rOut, y + s0 * rOut,
                    x + c1 * rOut, y + s1 * rOut, r, g, b, a);
            pushTri(x + c0 * rIn,  y + s0 * rIn,
                    x + c1 * rOut, y + s1 * rOut,
                    x + c1 * rIn,  y + s1 * rIn, r, g, b, a);
        }
    };
    auto pushQuad = [&](float x, float y, float w, float h, float r, float g, float b, float a) {
        pushTri(x, y, x + w, y, x + w, y + h, r, g, b, a);
        pushTri(x, y, x + w, y + h, x, y + h, r, g, b, a);
    };
    auto pushDiamond = [&](float x, float y, float s, float r, float g, float b, float a) {
        pushTri(x, y - s, x + s, y, x, y + s, r, g, b, a);
        pushTri(x, y - s, x, y + s, x - s, y, r, g, b, a);
    };

    // 1. Dark military radar background disc
    pushDisc(cx, cy, R, 36, 0.02f, 0.09f, 0.04f, 0.72f);

    // 2. Player forward FOV cone (pointing UP = crosshair direction, +-28 deg)
    {
        const float fovHalf = 28.0f * kPi / 180.0f;
        const int segs = 10;
        for (int i = 0; i < segs; ++i) {
            float a0 = -kPi * 0.5f - fovHalf + (2.0f * fovHalf * i) / segs;
            float a1 = -kPi * 0.5f - fovHalf + (2.0f * fovHalf * (i + 1)) / segs;
            pushTri(cx, cy,
                    cx + std::cos(a0) * R, cy + std::sin(a0) * R,
                    cx + std::cos(a1) * R, cy + std::sin(a1) * R,
                    0.25f, 0.92f, 0.38f, 0.16f);
        }
    }

    // 3. Rotating radar sweep trail
    {
        float sweep = std::fmod(timeSec * 1.8f, 2.0f * kPi);
        const int steps = 8;
        const float arc = 0.55f;
        for (int i = 0; i < steps; ++i) {
            float t0 = static_cast<float>(i) / steps;
            float t1 = static_cast<float>(i + 1) / steps;
            float a0 = sweep - arc * (1.0f - t0);
            float a1 = sweep - arc * (1.0f - t1);
            pushTri(cx, cy,
                    cx + std::cos(a0) * R, cy + std::sin(a0) * R,
                    cx + std::cos(a1) * R, cy + std::sin(a1) * R,
                    0.22f, 0.95f, 0.36f, 0.02f + 0.14f * t1);
        }
    }

    // 4. Concentric range rings, crosshair axes, and tactical outer rim
    pushRing(cx, cy, R * 0.33f - 0.6f, R * 0.33f + 0.6f, 32, 0.25f, 0.85f, 0.35f, 0.28f);
    pushRing(cx, cy, R * 0.66f - 0.6f, R * 0.66f + 0.6f, 32, 0.25f, 0.85f, 0.35f, 0.28f);
    pushQuad(cx - R, cy - 0.6f, R * 2.0f, 1.2f, 0.25f, 0.85f, 0.35f, 0.22f);
    pushQuad(cx - 0.6f, cy - R, 1.2f, R * 2.0f, 0.25f, 0.85f, 0.35f, 0.22f);
    pushRing(cx, cy, R - 2.0f, R + 0.5f, 40, 0.35f, 0.95f, 0.42f, 0.78f);

    // Small upward pointer on top rim
    pushTri(cx, cy - R - 6.0f, cx - 5.0f, cy - R + 1.0f, cx + 5.0f, cy - R + 1.0f, 0.55f, 1.0f, 0.55f, 0.92f);

    // 5. Transform world (wx, wz) into camera-relative radar (right, forward) matching Bh2Engine::setviewmatrix()
    const float num = -engine.cameray * (kPi / 180.0f);
    const float cosY = std::cos(num);
    const float sinY = std::sin(num);
    constexpr float kRadarRange = 12000.0f;

    auto plotBlip = [&](int objId, int kind) {
        if (objId < 0 || objId >= bh2::core::Bh2Engine::OBJECTCOUNT) return;
        const auto& obj = engine.Object[objId];
        if (obj.Visible == 0) return;

        const auto& ex = engine.Extra[objId];
        if (kind == 0) {
            // Soldiers stay Visible=1 while dying (Mode 50..74) and as corpses (Mode 0) with Alive still 1.
            // Living soldiers strictly have Mode in [1..41].
            if (ex.Mode < 1 || ex.Mode > 41) return;
        } else if (kind == 1 || kind == 2) {
            // Vehicles & aircraft: Alive drops to <=0 and Mode becomes 13 (crashing/burning) or 0 (wreck).
            if (ex.Alive <= 0 || ex.Mode <= 0 || ex.Mode == 13) return;
        }

        // Parachuting soldiers & supply crates inherit world XZ from their parent parachute object
        int posId = objId;
        if (obj.Parent >= 0 && obj.Parent < bh2::core::Bh2Engine::OBJECTCOUNT && engine.Object[obj.Parent].Visible != 0) {
            posId = obj.Parent;
        }
        float wx = engine.Object[posId].TranslateX;
        float wz = engine.Object[posId].TranslateZ;
        float right =  wx * cosY + wz * sinY;
        float fwd   =  wx * sinY - wz * cosY;

        float dist = std::sqrt(right * right + fwd * fwd);
        if (dist < 1.0f) return;
        float norm = std::min(dist / kRadarRange, 1.0f);
        float rMapped = std::pow(norm, 0.78f) * (R * 0.90f);
        float px = cx + (right / dist) * rMapped;
        float py = cy - (fwd   / dist) * rMapped;

        if (kind == 0) {
            // Living soldier / paratrooper: bright red dot
            pushDisc(px, py, 3.2f, 8, 1.0f, 0.24f, 0.18f, 0.96f);
        } else if (kind == 1) {
            // Living tank / APC: amber-orange square
            pushQuad(px - 3.8f, py - 3.8f, 7.6f, 7.6f, 1.0f, 0.68f, 0.12f, 0.98f);
        } else if (kind == 2) {
            // Living aircraft (Jet / Bomber / Cobra / Heli / C-130): bright cyan diamond
            pushDiamond(px, py, 5.0f, 0.22f, 0.94f, 1.0f, 0.98f);
        } else {
            // Supply crate: bright green small square
            pushQuad(px - 2.6f, py - 2.6f, 5.2f, 5.2f, 0.30f, 1.0f, 0.42f, 0.92f);
        }
    };

    // Draw supply crates, then living infantry (including parachuting), then armor, then aircraft on top
    for (int i = bh2::core::Bh2Engine::HBOX; i <= bh2::core::Bh2Engine::ENDBOX; ++i) plotBlip(i, 3);
    for (int i = bh2::core::Bh2Engine::SOLDIERA; i <= bh2::core::Bh2Engine::SOLDIERZ; ++i) plotBlip(i, 0);
    for (int i = bh2::core::Bh2Engine::TANKA; i <= bh2::core::Bh2Engine::TANKZ; ++i) plotBlip(i, 1);
    for (int i = bh2::core::Bh2Engine::APCA; i <= bh2::core::Bh2Engine::APCZ; ++i) plotBlip(i, 1);
    for (int i = bh2::core::Bh2Engine::JETA; i <= bh2::core::Bh2Engine::JETZ; ++i) plotBlip(i, 2);
    for (int i = bh2::core::Bh2Engine::BOMBER1; i <= bh2::core::Bh2Engine::BOMBER9; ++i) plotBlip(i, 2);
    for (int i = bh2::core::Bh2Engine::COBRAA; i <= bh2::core::Bh2Engine::COBRAZ; ++i) plotBlip(i, 2);
    for (int i = bh2::core::Bh2Engine::HEL1; i <= bh2::core::Bh2Engine::HEL8; ++i) plotBlip(i, 2);
    for (int i = bh2::core::Bh2Engine::C130A; i <= bh2::core::Bh2Engine::C130Z; ++i) plotBlip(i, 2);

    // Player bunker center dot
    pushDisc(cx, cy, 3.4f, 10, 1.0f, 1.0f, 1.0f, 0.98f);

    Flush2d(m_whiteTex);
}

void GlesRenderer::RenderGame(bh2::core::Bh2Engine& engine,
                              bool widescreen,
                              bool showCrosshair,
                              bool filterDistantSoldiers,
                              bool showRadar,
                              float timeSec,
                              int screenW,
                              int screenH) {
    BindEngine(engine);

    int vx = 0, vy = 0, vw = screenW, vh = screenH;
    if (!widescreen) {
        vw = (screenH * 4) / 3;
        vx = (screenW - vw) / 2;
    }

    glViewport(vx, vy, vw, vh);
    glUseProgram(m_prog3d);
    glUniform4f(m_uBaseColor, 1.0f, 1.0f, 1.0f, 1.0f);

    float amb = (engine.daytime != 0) ? 0.36f : 0.14f;
    glUniform3f(m_uAmbient, amb, amb, amb);

    // Upload 8 lights
    float lPos[32]{}, lDir[32]{}, lPar[32]{};
    for (int i = 0; i < 8; ++i) {
        const auto& L = engine.RenderList.Lights[i];
        lPos[i * 4 + 0] = L.px; lPos[i * 4 + 1] = L.py; lPos[i * 4 + 2] = L.pz;
        lDir[i * 4 + 0] = L.dx; lDir[i * 4 + 1] = L.dy; lDir[i * 4 + 2] = L.dz;
        lPar[i * 4 + 0] = static_cast<float>(static_cast<int>(L.Type));
        lPar[i * 4 + 1] = L.Brightness;
        lPar[i * 4 + 2] = L.FalloffRecip;
        lPar[i * 4 + 3] = L.ConeK;
    }
    glUniform4fv(m_uLightPos, 8, lPos);
    glUniform4fv(m_uLightDir, 8, lDir);
    glUniform4fv(m_uLightParams, 8, lPar);

    float proj[16];
    MakeProj(static_cast<float>(engine.windowsize > 0 ? engine.windowsize : 640),
             static_cast<float>(engine.windowheight > 0 ? engine.windowheight : 480),
             proj);

    glDisable(GL_CULL_FACE);
    for (const auto& d : engine.RenderList.Draws) {
        if (!showCrosshair && d.Object == 535) continue;
        EmitObjectGeometry(engine, d, proj, filterDistantSoldiers);
    }
    EmitSortedPolys(engine, proj, filterDistantSoldiers);

    // HUD pass in engine.windowsize x engine.windowheight mapped onto viewport
    glViewport(vx, vy, vw, vh);
    DrawHud(engine);

    // Restore full 1280x720 viewport for Switch overlays & crisp circular Radar
    glViewport(0, 0, screenW, screenH);
    if (showRadar) {
        DrawRadar(engine, timeSec);
    }
}

void GlesRenderer::Flush2d(uint32_t tex) {
    if (m_verts2d.empty()) return;
    glUseProgram(m_prog2d);
    float ortho[16];
    MakeOrtho(0.0f, m_2dW, m_2dH, 0.0f, -1.0f, 1.0f, ortho);
    glUniformMatrix4fv(m_u2dProj, 1, GL_FALSE, ortho);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex ? tex : m_whiteTex);
    glUniform1i(m_u2dTex, 0);

    const GLsizei stride = 8 * sizeof(float);
    const float* p = m_verts2d.data();
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, stride, p + 0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, stride, p + 2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, stride, p + 4);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(m_verts2d.size() / 8));
    m_verts2d.clear();
}

void GlesRenderer::DrawRect(float x, float y, float w, float h, float r, float g, float b, float a) {
    float x2 = x + w, y2 = y + h;
    m_verts2d.insert(m_verts2d.end(), {
        x,  y,  0, 0, r, g, b, a,
        x2, y,  1, 0, r, g, b, a,
        x2, y2, 1, 1, r, g, b, a,
        x,  y,  0, 0, r, g, b, a,
        x2, y2, 1, 1, r, g, b, a,
        x,  y2, 0, 1, r, g, b, a
    });
    Flush2d(m_whiteTex);
}

void GlesRenderer::DrawTexture(uint32_t texId, float x, float y, float w, float h,
                               float u0, float v0, float u1, float v1,
                               float r, float g, float b, float a) {
    if (!texId) return;
    float x2 = x + w, y2 = y + h;
    m_verts2d.insert(m_verts2d.end(), {
        x,  y,  u0, v0, r, g, b, a,
        x2, y,  u1, v0, r, g, b, a,
        x2, y2, u1, v1, r, g, b, a,
        x,  y,  u0, v0, r, g, b, a,
        x2, y2, u1, v1, r, g, b, a,
        x,  y2, u0, v1, r, g, b, a
    });
    Flush2d(texId);
}

void GlesRenderer::DrawText(const std::string& utf8, float x, float y, float height,
                            float r, float g, float b, float a,
                            bool centered, bool shadow) {
    if (!m_loc || !m_fontTex || utf8.empty()) return;
    const std::string text = m_loc->Text(utf8);
    if (text.empty()) return;
    float scale = height / static_cast<float>(bh2::assets::Localization::CellHeight);
    if (centered) {
        x -= m_loc->MeasureWidth(text, height) * 0.5f;
    }
    auto cps = bh2::assets::Localization::DecodeUtf8(text);
    auto emit = [&](float ox, float oy, float cr, float cg, float cb, float ca) {
        float cx = ox;
        for (uint32_t cp : cps) {
            const auto* gl = m_loc->GetGlyph(cp);
            if (!gl) continue;
            float gw = static_cast<float>(gl->advance) * scale;
            float gh = height;
            float x2 = cx + gw, y2 = oy + gh;
            m_verts2d.insert(m_verts2d.end(), {
                cx, oy, gl->u0, gl->v0, cr, cg, cb, ca,
                x2, oy, gl->u1, gl->v0, cr, cg, cb, ca,
                x2, y2, gl->u1, gl->v1, cr, cg, cb, ca,
                cx, oy, gl->u0, gl->v0, cr, cg, cb, ca,
                x2, y2, gl->u1, gl->v1, cr, cg, cb, ca,
                cx, y2, gl->u0, gl->v1, cr, cg, cb, ca
            });
            cx += gw;
        }
        Flush2d(m_fontTex);
    };
    if (shadow) emit(x + 2.0f, y + 2.0f, 0.0f, 0.0f, 0.0f, a * 0.75f);
    emit(x, y, r, g, b, a);
}

void GlesRenderer::DrawModel3db(const bh2::assets::Model3db& model,
                                const std::unordered_map<std::string, uint32_t>& texMap,
                                float cx, float cy, float /*scale*/, float yawRad, float pitchRad) {
    // Compute bounding box to auto-center and auto-fit any .3DB vehicle cleanly
    float minX = 1e9f, minY = 1e9f, minZ = 1e9f;
    float maxX = -1e9f, maxY = -1e9f, maxZ = -1e9f;
    bool anyVert = false;
    auto measureNode = [&](auto&& self, const bh2::assets::Model3db::Node& node) -> void {
        for (size_t i = 0; i + 2 < node.positions.size(); i += 3) {
            float x = node.positions[i + 0] + node.offsetX;
            float y = node.positions[i + 1] + node.offsetY;
            float z = node.positions[i + 2] + node.offsetZ;
            minX = std::min(minX, x); maxX = std::max(maxX, x);
            minY = std::min(minY, y); maxY = std::max(maxY, y);
            minZ = std::min(minZ, z); maxZ = std::max(maxZ, z);
            anyVert = true;
        }
        for (const auto& ch : node.children) self(self, ch);
    };
    for (const auto& root : model.roots) measureNode(measureNode, root);
    if (!anyVert) return;

    float midX = 0.5f * (minX + maxX);
    float midY = 0.5f * (minY + maxY);
    float midZ = 0.5f * (minZ + maxZ);
    float dx = maxX - minX, dy = maxY - minY, dz = maxZ - minZ;
    float radius = 0.5f * std::sqrt(dx * dx + dy * dy + dz * dz);
    float fitScale = (radius > 0.001f) ? (195.0f / radius) : 1.0f;

    glClear(GL_DEPTH_BUFFER_BIT);
    glUseProgram(m_prog3d);
    glUniform3f(m_uAmbient, 0.45f, 0.45f, 0.45f);
    float lp[32]{}, ld[32]{}, lpa[32]{}, lmask[8]{1.0f, 0, 0, 0, 0, 0, 0, 0};
    ld[0] = -0.4f; ld[1] = 0.8f; ld[2] = 0.5f;
    lpa[0] = 1.0f; lpa[1] = 0.85f;
    glUniform4fv(m_uLightPos, 8, lp);
    glUniform4fv(m_uLightDir, 8, ld);
    glUniform4fv(m_uLightParams, 8, lpa);
    glUniform1fv(m_uLightMask, 8, lmask);

    float cyaw = std::cos(yawRad), syaw = std::sin(yawRad);
    float cp = std::cos(pitchRad), sp = std::sin(pitchRad);

    float proj[16];
    MakeOrtho(0.0f, 1280.0f, 720.0f, 0.0f, -2000.0f, 2000.0f, proj);
    float m[16];
    MakeIdentity(m);
    // Note: Y is flipped for screen-space ortho (+Y down -> -fitScale on Y)
    m[0] = cyaw * fitScale;
    m[1] = -sp * syaw * fitScale;
    m[2] = -cp * syaw * fitScale;
    m[4] = 0.0f;
    m[5] = -cp * fitScale;
    m[6] = sp * fitScale;
    m[8] = syaw * fitScale;
    m[9] = sp * cyaw * fitScale;
    m[10] = cp * cyaw * fitScale;
    m[12] = cx;
    m[13] = cy;
    m[14] = 0.0f;

    float mvp[16];
    MatMul4(proj, m, mvp);
    glUniformMatrix4fv(m_uModel, 1, GL_FALSE, m);
    glUniformMatrix4fv(m_uMvp, 1, GL_FALSE, mvp);
    glUniform4f(m_uBaseColor, 1, 1, 1, 1);

    auto drawNode = [&](auto&& self, const bh2::assets::Model3db::Node& node) -> void {
        for (const auto& grp : node.groups) {
            uint32_t tex = m_whiteTex;
            bool useTex = false;
            float r = 0.8f, g = 0.8f, b = 0.75f;
            if (grp.material >= 0 && grp.material < static_cast<int>(model.materials.size())) {
                const auto& mat = model.materials[grp.material];
                r = std::clamp(mat.difR(), 0.2f, 1.0f);
                g = std::clamp(mat.difG(), 0.2f, 1.0f);
                b = std::clamp(mat.difB(), 0.2f, 1.0f);
                if (!mat.diffuseMap.empty()) {
                    auto it = texMap.find(mat.diffuseMap);
                    if (it != texMap.end() && it->second != 0) {
                        tex = it->second;
                        useTex = true;
                        r = g = b = 1.0f;
                    }
                }
            }
            for (int cIdx : grp.corners) {
                if (cIdx < 0 || cIdx >= static_cast<int>(node.cornerPosition.size())) continue;
                int pIdx = node.cornerPosition[cIdx];
                if (pIdx * 3 + 2 >= static_cast<int>(node.positions.size())) continue;
                float x = (node.positions[pIdx * 3 + 0] + node.offsetX) - midX;
                float y = (node.positions[pIdx * 3 + 1] + node.offsetY) - midY;
                float z = (node.positions[pIdx * 3 + 2] + node.offsetZ) - midZ;
                float nx = node.cornerNormal[cIdx * 3 + 0];
                float ny = node.cornerNormal[cIdx * 3 + 1];
                float nz = node.cornerNormal[cIdx * 3 + 2];
                float u = node.cornerUv[cIdx * 2 + 0];
                float v = 1.0f - node.cornerUv[cIdx * 2 + 1];
                m_verts3d.insert(m_verts3d.end(), {x, y, z, nx, ny, nz, u, v, r, g, b, 1.0f});
            }
            Flush3d(0, true, true, false, tex, useTex, 1);
        }
        for (const auto& ch : node.children) self(self, ch);
    };

    for (const auto& root : model.roots) {
        drawNode(drawNode, root);
    }
}

} // namespace bh2::render
