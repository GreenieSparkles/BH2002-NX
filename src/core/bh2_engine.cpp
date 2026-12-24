#include "bh2_engine.hpp"
#include "bh2_level.hpp"
#include "../platform/fs.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

namespace bh2::core {

static constexpr uint32_t fnv1a(const char* s, size_t len) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < len; ++i) {
        h ^= static_cast<uint8_t>(s[i]);
        h *= 16777619u;
    }
    return h;
}
static constexpr uint32_t fnv1a(std::string_view s) {
    return fnv1a(s.data(), s.size());
}


int Bh2Engine::rand() {
    randomState = randomState * 1103515245u + 12345u;
    return static_cast<int>((randomState >> 16) & 0x7FFF);
}

std::string Bh2Engine::LevelFileName(int lvl) {
    char buf[32];
    if (lvl <= 9) std::snprintf(buf, sizeof(buf), "Level_0%d", lvl);
    else if (lvl > 99) {
        int base = (lvl / 10) * 10;
        std::snprintf(buf, sizeof(buf), "Level_%d", lvl - base + 91);
    } else std::snprintf(buf, sizeof(buf), "Level_%d", lvl);
    return buf;
}

bool Bh2Engine::ReadFile(const std::string& name, std::vector<uint8_t>& out) {
    if (bh2::fs::ReadAllBytes("BH2Game/" + name, out)) return true;
    LoadDiagnostics.push_back("Missing file: " + name);
    return false;
}

Bh2Surface* Bh2Engine::GetSurface(int id) {
    if (id > 0 && id <= static_cast<int>(Surfaces.size())) return &Surfaces[id - 1];
    return nullptr;
}

void Bh2Engine::LoadInto(const std::string& name, int offset, int count) {
    std::vector<uint8_t> data;
    if (!ReadFile(name, data)) return;
    CopyPart(data, offset, count);
}

void Bh2Engine::CopyPart(const std::vector<uint8_t>& data, int offset, int count) {
    if (!data.empty() && count > 0) {
        int avail = static_cast<int>(data.size()) - offset;
        int num = std::max(0, std::min(count, avail));
        if (num > 0) {
            int copyN = std::min(num, static_cast<int>(texturemem.size()));
            std::memcpy(texturemem.data(), data.data() + offset, copyN);
        }
    }
}

int Bh2Engine::AddSurface(const std::string& file, int width, int height, int frame, bool colorKey, int) {
    Bh2Surface s;
    s.Id = static_cast<int>(Surfaces.size()) + 1;
    s.File = file;
    s.Width = width;
    s.Height = height;
    s.Frame = frame;
    s.ColorKey = colorKey;
    int pxCount = std::max(0, width * height);
    s.Texels.resize(static_cast<size_t>(pxCount), 0);
    int num = std::min(pxCount, static_cast<int>(texturemem.size()) / 3);
    int num3 = 0;
    for (int i = 0; i < num; ++i) {
        s.Texels[i] = static_cast<uint16_t>(
            ((texturemem[num3] >> 3) << 11) |
            ((texturemem[num3 + 1] >> 2) << 5) |
            (texturemem[num3 + 2] >> 3));
        num3 += 3;
    }
    Surfaces.push_back(std::move(s));
    return static_cast<int>(Surfaces.size());
}

void Bh2Engine::Load(int index, const std::string& file, int fileBytes, int header, int rate, int volume, int duplicates) {
    int count = std::max(0, fileBytes - header);
    auto sd = std::make_shared<Bh2SoundData>();
    sd->File = file;
    sd->SampleRate = rate;
    sd->InitialVolume = volume;
    sd->Samples.assign(count, 128);
    std::vector<uint8_t> raw;
    if (ReadFile(file, raw) && static_cast<int>(raw.size()) > header) {
        int n = std::min(count, static_cast<int>(raw.size()) - header);
        std::memcpy(sd->Samples.data(), raw.data() + header, n);
        sd->MissingBytes = count - n;
    } else {
        sd->MissingBytes = count;
    }
    for (int j = 0; j <= duplicates && (index + j) < 68; ++j) {
        SoundData[index + j] = sd;
    }
}

void Bh2Engine::IDirectSoundBuffer_Play(int buffer, int, int, int flags) {
    if (buffer >= 0 && buffer < 68 && SoundData[buffer]) {
        bufferPlaying[buffer] = true;
        bufferLooping[buffer] = (flags & 1) != 0;
        SoundCommands.emplace_back(Bh2SoundCommandType::Play, buffer, flags);
    }
}

void Bh2Engine::IDirectSoundBuffer_Stop(int buffer) {
    if (buffer >= 0 && buffer < 68) {
        bufferPlaying[buffer] = false;
        SoundCommands.emplace_back(Bh2SoundCommandType::Stop, buffer, 0);
    }
}

void Bh2Engine::IDirectSoundBuffer_SetVolume(int buffer, int millibels) {
    if (buffer >= 0 && buffer < 68) {
        SoundCommands.emplace_back(Bh2SoundCommandType::SetVolume, buffer, millibels);
    }
}

void Bh2Engine::IDirectSoundBuffer_GetStatus(int buffer, int& status) {
    status = (buffer >= 0 && buffer < 68 && bufferPlaying[buffer]) ? 1 : 0;
}

void Bh2Engine::AdvanceAudio(double seconds) {
    for (int i = 0; i < 68; ++i) {
        if (!bufferPlaying[i] || !SoundData[i]) continue;
        double rate = static_cast<double>(SoundData[i]->SampleRate);
        double len = static_cast<double>(SoundData[i]->Samples.size());
        if (rate <= 0.0 || len <= 0.0) {
            bufferPlaying[i] = false;
            continue;
        }
        bufferCursor[i] += seconds * rate;
        if (bufferCursor[i] >= len) {
            if (bufferLooping[i]) {
                bufferCursor[i] = std::fmod(bufferCursor[i], len);
            } else {
                bufferCursor[i] = 0.0;
                bufferPlaying[i] = false;
            }
        }
    }
}

void Bh2Engine::Text(int x, int y, int colorref, const std::string& s) {
    Bh2HudItem item;
    item.Kind = Bh2HudKind::Text;
    item.X = static_cast<float>(x);
    item.Y = static_cast<float>(y);
    item.Color = colorref;
    item.Text = s;
    Hud.push_back(std::move(item));
}

void Bh2Engine::Rect(float sx, float sy, float sw, float sh, int scolor) {
    Bh2HudItem item;
    item.Kind = Bh2HudKind::Rect;
    item.X = sx; item.Y = sy; item.W = sw; item.H = sh;
    item.Color = scolor;
    Hud.push_back(std::move(item));
}

void Bh2Engine::Icon(int inumber, float sx, float sy) {
    float w = 0.0f, h = 0.0f, u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f;
    switch (inumber) {
        case 0: w = 39.0f;  h = 31.0f; u0 = 0.0f;  v0 = 0.0f;  u1 = 39.0f;  v1 = 31.0f;  break;
        case 1: w = 7.0f;   h = 31.0f; u0 = 56.0f; v0 = 0.0f;  u1 = 63.0f;  v1 = 31.0f;  break;
        case 2: return;
        case 3: w = 63.0f;  h = 31.0f; u0 = 0.0f;  v0 = 32.0f; u1 = 63.0f;  v1 = 63.0f;  break;
        case 4: w = 63.0f;  h = 31.0f; u0 = 63.0f; v0 = 32.0f; u1 = 127.0f; v1 = 63.0f;  break;
        case 5: w = 127.0f; h = 31.0f; u0 = 0.0f;  v0 = 64.0f; u1 = 127.0f; v1 = 95.0f;  break;
        case 6: w = 255.0f; h = 48.0f; u0 = 0.0f;  v0 = 96.0f; u1 = 127.0f; v1 = 127.0f; break;
    }
    Bh2HudItem item;
    item.Kind = Bh2HudKind::Icon;
    item.X = sx; item.Y = sy; item.W = w; item.H = h;
    item.U0 = u0 / 127.0f; item.V0 = v0 / 127.0f;
    item.U1 = u1 / 127.0f; item.V1 = v1 / 127.0f;
    Hud.push_back(std::move(item));
}

Bh2RasterState Bh2Engine::CurrentState() const {
    return {rsColor, rsSurface, rsType, rsZEnable, rsZWrite, rsColorKey};
}

void Bh2Engine::TransformLight(const ObjectInfo& o, int p, int b3) {
    int num = -1;
    for (int i = 0; i < 8; ++i) {
        if (lightarray[i] == p) { num = i; break; }
    }
    if (num < 0) return;
    Bh2Light& L = lights[num];
    switch (b3) {
        case 68: {
            float f10 = mem[p + 1].f, f11 = mem[p + 2].f, f12 = mem[p + 3].f;
            L.Type = Bh2LightType::Distant;
            L.dx = f10 * o.Mat1 + f11 * o.Mat4 + f12 * o.Mat7;
            L.dy = f10 * o.Mat2 + f11 * o.Mat5 + f12 * o.Mat8;
            L.dz = f10 * o.Mat3 + f11 * o.Mat6 + f12 * o.Mat9;
            L.Brightness = mem[p + 7].f;
            break;
        }
        case 72: {
            float f7 = mem[p + 1].f, f8 = mem[p + 2].f, f9 = mem[p + 3].f;
            L.Type = Bh2LightType::Point;
            L.px = f7 * o.Mat1 + f8 * o.Mat4 + f9 * o.Mat7 + o.Mat10;
            L.py = f7 * o.Mat2 + f8 * o.Mat5 + f9 * o.Mat8 + o.Mat11;
            L.pz = f7 * o.Mat3 + f8 * o.Mat6 + f9 * o.Mat9 + o.Mat12;
            L.FalloffRecip = mem[p + 7].f;
            L.Brightness = mem[p + 8].f;
            break;
        }
        default: {
            float f = mem[p + 1].f, f2 = mem[p + 2].f, f3 = mem[p + 3].f;
            float f4 = mem[p + 4].f, f5 = mem[p + 5].f, f6 = mem[p + 6].f;
            L.Type = Bh2LightType::Spot;
            L.px = f * o.Mat1 + f2 * o.Mat4 + f3 * o.Mat7 + o.Mat10;
            L.py = f * o.Mat2 + f2 * o.Mat5 + f3 * o.Mat8 + o.Mat11;
            L.pz = f * o.Mat3 + f2 * o.Mat6 + f3 * o.Mat9 + o.Mat12;
            L.dx = f4 * o.Mat1 + f5 * o.Mat4 + f6 * o.Mat7;
            L.dy = f4 * o.Mat2 + f5 * o.Mat5 + f6 * o.Mat8;
            L.dz = f4 * o.Mat3 + f5 * o.Mat6 + f6 * o.Mat9;
            L.ConeK = mem[p + 13].f;
            L.FalloffRecip = mem[p + 14].f;
            L.Brightness = mem[p + 15].f;
            break;
        }
    }
}

void Bh2Engine::QueueSorted(const ObjectInfo& o, int p, int sides) {
    Bh2RenderList& renderList = RenderList;
    size_t need = static_cast<size_t>(renderList.SortedVertexCount + sides) * 6;
    if (need > renderList.SortedVertices.size()) {
        renderList.SortedVertices.resize(std::max(need, renderList.SortedVertices.size() * 2), 0.0f);
    }
    int sortedVertexCount = renderList.SortedVertexCount;
    int num2 = p + 1;
    int num3 = p + 1 + sides * 3;
    int num4 = -1;
    bool flag = false;
    for (int num5 = 0; num5 < sides; ++num5) {
        float f = mem[num2].f, f2 = mem[num2 + 1].f, f3 = mem[num2 + 2].f;
        float num6 = f * o.Mat1 + f2 * o.Mat4 + f3 * o.Mat7 + o.Mat10;
        float num7 = f * o.Mat2 + f2 * o.Mat5 + f3 * o.Mat8 + o.Mat11;
        float num8 = f * o.Mat3 + f2 * o.Mat6 + f3 * o.Mat9 + o.Mat12;
        int num9 = RoundInt(0.0f - num8);
        if (num9 < 10 || num9 > 32700) flag = true;
        if (num9 > num4) num4 = num9;
        int num10 = (sortedVertexCount + num5) * 6;
        renderList.SortedVertices[num10 + 0] = num6;
        renderList.SortedVertices[num10 + 1] = num7;
        renderList.SortedVertices[num10 + 2] = num8;
        renderList.SortedVertices[num10 + 3] = mem[num3].f;
        renderList.SortedVertices[num10 + 4] = mem[num3 + 1].f;
        renderList.SortedVertices[num10 + 5] = mem[num3 + 2].f;
        num2 += 3;
        num3 += 3;
    }
    if (flag) {
        renderList.ClippedSortPolys++;
        return;
    }
    renderList.SortedVertexCount += sides;
    int num11 = 8191 - static_cast<int>(static_cast<uint32_t>(num4) >> 2);
    if (num11 < 0 || num11 >= 8192) {
        renderList.ClippedSortPolys++;
        return;
    }
    auto& list = buckets[num11];
    if (list.empty()) usedBuckets.push_back(num11);
    list.push_back({rsTexNums, rsType, sides, sortedVertexCount});
}

void Bh2Engine::SortPhase() {
    Bh2RenderList& renderList = RenderList;
    if (usedBuckets.empty()) return;
    std::sort(usedBuckets.begin(), usedBuckets.end());
    rsZWrite = false;
    rsColor = 16777215;
    for (int usedBucket : usedBuckets) {
        auto& list = buckets[usedBucket];
        for (const auto& item : list) {
            ApplyTexture(item.TexNums, item.Type);
            renderList.Sorted.push_back({item.Sides, item.VertexStart, CurrentState()});
        }
        list.clear();
    }
    usedBuckets.clear();
    rsZWrite = true;
}

void Bh2Engine::Render() {
    Bh2RenderList& list = RenderList;
    list.Clear();
    if (!RenderEnabled) return;
    int obj = -1;
    ObjectInfo* objectInfo = nullptr;
    int plist = 0;
    bool flag = true;
    int runStart = -1;
    int runPolys = 0;
    Bh2PolyClass runClass = Bh2PolyClass::Smooth;
    int runObj = -1;
    int num = 0;

    auto Flush = [&]() {
        if (runPolys > 0) {
            const ObjectInfo& o2 = Object[runObj];
            Bh2Draw d;
            d.Object = runObj;
            d.Start = runStart;
            d.Polys = runPolys;
            d.Class = runClass;
            d.State = CurrentState();
            d.LightMask = o2.LightMask;
            d.m1 = o2.Mat1; d.m2 = o2.Mat2; d.m3 = o2.Mat3;
            d.m4 = o2.Mat4; d.m5 = o2.Mat5; d.m6 = o2.Mat6;
            d.m7 = o2.Mat7; d.m8 = o2.Mat8; d.m9 = o2.Mat9;
            d.m10 = o2.Mat10; d.m11 = o2.Mat11; d.m12 = o2.Mat12;
            d.Generation = IsDynamicObject(runObj) ? -1 : ((runStart >= ScratchStart) ? ScratchGeneration : 0);
            list.Draws.push_back(d);
        }
        runPolys = 0;
        runStart = -1;
    };

    auto AddPoly = [&](Bh2PolyClass c) {
        if (runPolys > 0 && (runClass != c || runObj != obj)) Flush();
        if (runPolys == 0) {
            runStart = plist;
            runClass = c;
            runObj = obj;
        }
        runPolys++;
    };

    int i = 0;
    int num2 = 0;
    int num3 = 0;
    while (true) {
        if (flag) {
            Flush();
            obj++;
            for (; obj < 650 && Object[obj].Visible == 0; obj++) {}
            if (obj >= 650 || Object[obj].Visible < 0) goto IL_0479;
            objectInfo = &Object[obj];
            plist = objectInfo->DataPtr;
            flag = false;
        }
        if (++num > 4000000) {
            LoadDiagnostics.push_back("Render guard tripped.");
            goto IL_0479;
        }
        i = mem[plist].i;
        num2 = (i >> 24) & 0xFF;
        num3 = (i >> 8) & 0xFF;
        if (num2 <= 36) {
            if (num2 > 12) {
                if (num2 <= 20) {
                    if (num2 == 16) {
                        if (BoundTest(*objectInfo, plist + 1, i & 0xFF) < 0) {
                            list.RejectedObjects++;
                            flag = true;
                        } else {
                            plist += num3;
                        }
                        continue;
                    }
                    if (num2 != 20) goto IL_043a;
                    AddPoly(Bh2PolyClass::Smooth);
                } else if (num2 != 24) {
                    if (num2 != 32) {
                        if (num2 != 36) goto IL_043a;
                        AddPoly(Bh2PolyClass::TexturedL);
                    } else {
                        AddPoly(Bh2PolyClass::Textured);
                    }
                } else {
                    AddPoly(Bh2PolyClass::SmoothL);
                }
                goto IL_0459;
            }
            if (num2 <= 4) {
                if (num2 == 0) {
                    if ((i & 1) != 0) { flag = true; continue; }
                    Flush();
                    goto IL_0481;
                }
                if (num2 == 4) {
                    Flush();
                    rsColor = mem[plist + 1].i & 0xFFFFFF;
                    plist += 2;
                    continue;
                }
            } else {
                switch (num2) {
                    case 8:
                        Flush();
                        ApplyTexture(mem[plist + 1].i, mem[plist + 2].i);
                        plist += 3;
                        continue;
                    case 12: {
                        Flush();
                        int i2 = mem[plist + 1].i;
                        int num4 = i2 >> 8;
                        int num5 = i2 & 0xFF;
                        if (num4 == 7) rsZEnable = (num5 != 0);
                        if (num4 == 14) rsZWrite = (num5 != 0);
                        plist += 2;
                        continue;
                    }
                }
            }
        } else if (num2 <= 52) {
            if (num2 <= 44) {
                if (num2 != 40) {
                    if (num2 != 44) goto IL_043a;
                    AddPoly(Bh2PolyClass::Reflected);
                } else {
                    Flush();
                    QueueSorted(*objectInfo, plist, i & 0xFF);
                }
                goto IL_0459;
            }
            if (num2 == 48 || num2 == 52) goto IL_03f8;
        } else if (num2 <= 60) {
            if (num2 == 56 || num2 == 60) goto IL_03f8;
        } else if (num2 == 68 || num2 == 72 || num2 == 76) {
            Flush();
            TransformLight(*objectInfo, plist, num2);
            plist += num3;
            continue;
        }
        goto IL_043a;
    IL_0481:
        SortPhase();
        break;
    IL_0479:
        Flush();
        goto IL_0481;
    IL_043a:
        Flush();
        if (num2 >= 128) {
            list.Aborted = true;
            break;
        }
        goto IL_0459;
    IL_03f8:
        Flush();
        list.Aborted = true;
        break;
    IL_0459:
        if (num3 == 0) flag = true;
        else plist += num3;
    }
    list.Lights = lights;
}

void Bh2Engine::LoadLevelCommands(const std::string& name, std::vector<LevelCommand>& out) {
    out.clear();
    std::vector<uint8_t> bytes;
    std::string err;
    if (ReadFile(name, bytes) && ParseLevelFile(name, bytes, out, err)) return;
    if (bh2::fs::ReadAllBytes("loc/original_levels/" + name, bytes) && ParseLevelFile(name, bytes, out, err)) return;
    if (name != "Level_99" && ReadFile("Level_99", bytes)) {
        ParseLevelFile("Level_99", bytes, out, err);
    }
}

Bh2Engine::Bh2Engine(const Bh2StartSettings& settings, uint32_t seed)
    : randomState(seed ? seed : 1u) {
    texturemem.resize(4194304, 0);
    buckets.resize(8192);
    ReadIn(settings);
    resetviewmatrix();
    for (int i = 0; i < 650; ++i) {
        Object[i].Visible = -1;
        Object[i].Parent = -1;
    }
    resetobjectmatrix(0);
    ReadShapes();
    Read3D();
    ReadLevel();
    InitPS1();
    InitPS2();
    SoundSetup();
    Running = (gamestatus == 3);
    Level = level;
    Paused = (gunmode > 3);
}


void Bh2Engine::DayTime()
    {
        int num = 0;
        if (daytime == 1)
        {
            Object[8].Visible = 1;
            Object[9].Visible = 0;
            Object[0].Visible = 1;
            Object[1].Visible = 0;
            for (num = 10; num <= 18; num++)
            {
                Object[num].LightMask = 1;
            }
            for (num = 37; num <= 217; num++)
            {
                Object[num].LightMask = 1;
            }
            for (num = 294; num <= 357; num++)
            {
                Object[num].LightMask = 1;
            }
            for (num = 454; num <= 469; num++)
            {
                Object[num].LightMask = 1;
            }
            for (num = 470; num <= 479; num++)
            {
                Object[num].LightMask = 1;
            }
            Object[532].LightMask = 1;
            Object[533].Visible = 1;
            Object[534].Visible = 0;
            for (num = 358; num <= 453; num++)
            {
                ChangeColor(num, 14145495);
            }
            ChangeColor(531, 16777215);
        }
        else
        {
            Object[8].Visible = 0;
            Object[9].Visible = 1;
            Object[0].Visible = 0;
            Object[533].Visible = 0;
            Object[534].Visible = 1;
            for (num = 358; num <= 453; num++)
            {
                ChangeColor(num, 2631720);
            }
            ChangeColor(531, 4210752);
        }
    }

void Bh2Engine::FrameManager()
    {
        int num = 0;
        for (num = 37; num <= 217; num++)
        {
            if (num == 49)
            {
                num = 73;
            }
            if (num == 85)
            {
                num = 117;
            }
            if (num == 133)
            {
                num = 142;
            }
            if (num == 154)
            {
                num = 178;
            }
            if (num == 186)
            {
                num = 210;
            }
            if (Object[num].Visible == 0 && --Extra[num].Delay == 0)
            {
                Object[num].Visible = 1;
                Extra[num].Mode = 1;
            }
        }
    }

void Bh2Engine::InitPS1()
    {
        int num = 0;
        for (num = 0; num < 80; num++)
        {
            Tracer[num].Visible = 0;
            Tracer[num].ScaleX = 1.5f;
            Tracer[num].ScaleY = 1.5f;
            Tracer[num].TranslateX = 0.0f;
            Tracer[num].TranslateY = 0.0f;
            Tracer[num].TranslateZ = 0.0f;
            Tracer[num].TranslateXInc = 0.0f;
            Tracer[num].TranslateYInc = 0.0f;
            Tracer[num].TranslateZInc = 0.0f;
            Tracer[num].Shade = 1.0f;
        }
        for (num = 0; num < 6; num++)
        {
            Projectile[num].Visible = 0;
            Projectile[num].ScaleX = 2.0f;
            Projectile[num].ScaleY = 2.0f;
            Projectile[num].TranslateX = 0.0f;
            Projectile[num].TranslateY = 0.0f;
            Projectile[num].TranslateZ = 0.0f;
            Projectile[num].TranslateXInc = 0.0f;
            Projectile[num].TranslateYInc = 0.0f;
            Projectile[num].TranslateZInc = 0.0f;
            Projectile[num].Shade = 1.0f;
        }
        for (num = 0; num < 4; num++)
        {
            Flare[num].Visible = 0;
            Flare[num].ScaleX = 1.0f;
            Flare[num].ScaleY = 1.0f;
            Flare[num].TranslateX = 0.0f;
            Flare[num].TranslateY = 0.0f;
            Flare[num].TranslateZ = 0.0f;
            Flare[num].TranslateXInc = 0.0f;
            Flare[num].TranslateYInc = 0.0f;
            Flare[num].TranslateZInc = 0.0f;
            Flare[num].Shade = 1.0f;
        }
        for (num = 0; num < 120; num++)
        {
            SmokeW[num].Visible = 0;
            SmokeW[num].ScaleX = 1.0f;
            SmokeW[num].ScaleY = 1.0f;
            SmokeW[num].TranslateX = 0.0f;
            SmokeW[num].TranslateY = 0.0f;
            SmokeW[num].TranslateZ = 0.0f;
            SmokeW[num].TranslateXInc = 0.0f;
            SmokeW[num].TranslateYInc = 0.0f;
            SmokeW[num].TranslateZInc = 0.0f;
            SmokeW[num].Shade = 1.0f;
        }
        for (num = 0; num < 156; num++)
        {
            SmokeB[num].Visible = 0;
            SmokeB[num].ScaleX = 1.0f;
            SmokeB[num].ScaleY = 1.0f;
            SmokeB[num].TranslateX = 0.0f;
            SmokeB[num].TranslateY = 0.0f;
            SmokeB[num].TranslateZ = 0.0f;
            SmokeB[num].TranslateXInc = 0.0f;
            SmokeB[num].TranslateYInc = 0.0f;
            SmokeB[num].TranslateZInc = 0.0f;
            SmokeB[num].Shade = 1.0f;
        }
        for (num = 0; num < 8; num++)
        {
            ExplodeV[num].Visible = 0;
            ExplodeV[num].ScaleX = 1.0f;
            ExplodeV[num].ScaleY = 1.0f;
            ExplodeV[num].TranslateX = 0.0f;
            ExplodeV[num].TranslateY = 0.0f;
            ExplodeV[num].TranslateZ = 0.0f;
            ExplodeV[num].TranslateXInc = 0.0f;
            ExplodeV[num].TranslateYInc = 0.0f;
            ExplodeV[num].TranslateZInc = 0.0f;
            ExplodeV[num].Shade = 1.0f;
        }
        for (num = 0; num < 32; num++)
        {
            ExplodeF[num].Visible = 0;
            ExplodeF[num].ScaleX = 1.0f;
            ExplodeF[num].ScaleY = 1.0f;
            ExplodeF[num].TranslateX = 0.0f;
            ExplodeF[num].TranslateY = 0.0f;
            ExplodeF[num].TranslateZ = 0.0f;
            ExplodeF[num].TranslateXInc = 0.0f;
            ExplodeF[num].TranslateYInc = 0.0f;
            ExplodeF[num].TranslateZInc = 0.0f;
            ExplodeF[num].Shade = 1.0f;
        }
        for (num = 8; num < 16; num++)
        {
            ExplodeF[num].ScaleX = 0.25f;
            ExplodeF[num].ScaleY = 0.25f;
        }
        for (num = 0; num < 8; num++)
        {
            ExplodeA[num].Visible = 0;
            ExplodeA[num].ScaleX = 1.0f;
            ExplodeA[num].ScaleY = 1.0f;
            ExplodeA[num].TranslateX = 0.0f;
            ExplodeA[num].TranslateY = 0.0f;
            ExplodeA[num].TranslateZ = 0.0f;
            ExplodeA[num].TranslateXInc = 0.0f;
            ExplodeA[num].TranslateYInc = 0.0f;
            ExplodeA[num].TranslateZInc = 0.0f;
            ExplodeA[num].Shade = 1.0f;
        }
        for (num = 0; num < 12; num++)
        {
            Fire[num].Visible = 0;
            Fire[num].ScaleX = 1.0f;
            Fire[num].ScaleY = 1.0f;
            Fire[num].TranslateX = 0.0f;
            Fire[num].TranslateY = 0.0f;
            Fire[num].TranslateZ = 0.0f;
            Fire[num].TranslateXInc = 0.0f;
            Fire[num].TranslateYInc = 0.0f;
            Fire[num].TranslateZInc = 0.0f;
            Fire[num].Shade = 1.0f;
        }
        for (num = 0; num < 8; num++)
        {
            Grenade[num].Visible = 0;
            Grenade[num].ScaleX = 1.0f;
            Grenade[num].ScaleY = 1.0f;
            Grenade[num].TranslateX = 0.0f;
            Grenade[num].TranslateY = 0.0f;
            Grenade[num].TranslateZ = 0.0f;
            Grenade[num].TranslateXInc = 0.0f;
            Grenade[num].TranslateYInc = 0.0f;
            Grenade[num].TranslateZInc = 0.0f;
            Grenade[num].Shade = 1.0f;
        }
        for (num = 0; num < 8; num++)
        {
            DirtHit[num].Visible = 0;
            DirtHit[num].ScaleX = 2.0f;
            DirtHit[num].ScaleY = 2.0f;
            DirtHit[num].TranslateX = 0.0f;
            DirtHit[num].TranslateY = 0.0f;
            DirtHit[num].TranslateZ = 0.0f;
            DirtHit[num].TranslateXInc = 0.0f;
            DirtHit[num].TranslateYInc = 0.0f;
            DirtHit[num].TranslateZInc = 0.0f;
            DirtHit[num].Shade = 1.0f;
        }
        for (num = 0; num < 4; num++)
        {
            Blood[num].Visible = 0;
            Blood[num].ScaleX = 0.5f;
            Blood[num].ScaleY = 0.5f;
            Blood[num].TranslateX = 0.0f;
            Blood[num].TranslateY = 0.0f;
            Blood[num].TranslateZ = 0.0f;
            Blood[num].TranslateXInc = 0.0f;
            Blood[num].TranslateYInc = 0.0f;
            Blood[num].TranslateZInc = 0.0f;
            Blood[num].Shade = 1.0f;
        }
    }

void Bh2Engine::ExplodeObjectAir(int objnumber, int pcount, float ex, float ey, float ez)
    {
        int num = 0;
        int num2 = 0;
        int num3 = 0;
        int num4 = 0;
        int num5 = 0;
        int num6 = 0;
        int num7 = 0;
        int i = 0;
        int i2 = 0;
        int i3 = 0;
        int i4 = 0;
        int i5 = 0;
        Object[objnumber].Visible = 0;
        ExplodeA[explodeafifo].Visible = 1;
        ExplodeA[explodeafifo].TranslateX = ex;
        ExplodeA[explodeafifo].TranslateY = ey;
        ExplodeA[explodeafifo].TranslateZ = ez;
        ExplodeA[explodeafifo].ScaleX = 4.0f;
        ExplodeA[explodeafifo].ScaleY = 4.0f;
        Texture[65 + explodeafifo].frame = 0;
        if (++explodeafifo > 7)
        {
            explodeafifo = 0;
        }
        ScratchGeneration++;
        num = Object[objnumber].DataPtr;
        num2 = memptr;
        num3 = 536;
        for (num5 = 536; num5 < 650; num5++)
        {
            Object[num5].Visible = -1;
        }
        do
        {
            Object[num3].Visible = 1;
            Object[num3].DataPtr = num2;
            Object[num3].RotateX = Object[objnumber].RotateX;
            Object[num3].RotateY = Object[objnumber].RotateY;
            Object[num3].RotateZ = Object[objnumber].RotateZ;
            Object[num3].TranslateX = Object[objnumber].TranslateX;
            Object[num3].TranslateY = Object[objnumber].TranslateY;
            Object[num3].TranslateZ = Object[objnumber].TranslateZ;
            Object[num3].Mat1 = 1.0f;
            Object[num3].Mat2 = 0.0f;
            Object[num3].Mat3 = 0.0f;
            Object[num3].Mat4 = 0.0f;
            Object[num3].Mat5 = 1.0f;
            Object[num3].Mat6 = 0.0f;
            Object[num3].Mat7 = 0.0f;
            Object[num3].Mat8 = 0.0f;
            Object[num3].Mat9 = 1.0f;
            randomnumber = (rand() - 16384) / 2000;
            Object[num3].RotateXInc = randomnumber;
            randomnumber = (rand() - 16384) / 2000;
            Object[num3].RotateYInc = randomnumber;
            randomnumber = (rand() - 16384) / 2000;
            Object[num3].RotateZInc = randomnumber;
            randomnumber = (rand() - 16384) / 200;
            Extra[num3].TranslateX = randomnumber;
            randomnumber = (rand() - 16384) / 200;
            Extra[num3].TranslateZ = randomnumber;
            randomnumber = (rand() - 16384) / 200;
            Extra[num3].TranslateY = randomnumber;
            if (num3 != 536)
            {
                mem[num2++].i = i;
                mem[num2++].i = i2;
                mem[num2++].i = i3;
                mem[num2++].i = i4;
                mem[num2++].i = i5;
            }
            for (num5 = 0; num5 < pcount; num5++)
            {
                num4 = mem[num].i;
                if (num4 == 67109376)
                {
                    i = num4;
                    i2 = mem[num + 1].i;
                }
                if (num4 == 134218496)
                {
                    i3 = num4;
                    i4 = mem[num + 1].i;
                    i5 = mem[num + 2].i;
                }
                if (num4 != 1)
                {
                    num7 = mem[num].i & 0xFF00;
                    num7 >>= 8;
                    for (num6 = 0; num6 < num7; num6++)
                    {
                        mem[num2++] = mem[num++];
                    }
                }
                else
                {
                    num5 = 999;
                    mem[num2++].i = 1;
                }
            }
            if (num5 < 999)
            {
                mem[num2++].i = 1;
            }
            num3++;
        }
        while (mem[num].i != 1 && num3 < 649);
    }

void Bh2Engine::ExplodeObjectGround(int objnumber, int pcount, float ex, float ey, float ez)
    {
        int num = 0;
        int num2 = 0;
        int num3 = 0;
        int num4 = 0;
        int num5 = 0;
        int num6 = 0;
        int num7 = 0;
        int i = 0;
        int i2 = 0;
        int i3 = 0;
        int i4 = 0;
        int i5 = 0;
        Object[objnumber].Visible = 0;
        if (fabs(ex) > 400.0f || fabs(ez) > 400.0f)
        {
            ExplodeA[explodeafifo].Visible = 1;
            ExplodeA[explodeafifo].TranslateX = ex;
            ExplodeA[explodeafifo].TranslateY = ey;
            ExplodeA[explodeafifo].TranslateZ = ez;
            ExplodeA[explodeafifo].ScaleX = 4.0f;
            ExplodeA[explodeafifo].ScaleY = 4.0f;
            Texture[65 + explodeafifo].frame = 0;
            if (++explodeafifo > 7)
            {
                explodeafifo = 0;
            }
        }
        ScratchGeneration++;
        num = Object[objnumber].DataPtr;
        num2 = memptr;
        num3 = 536;
        for (num6 = 536; num6 < 650; num6++)
        {
            Object[num6].Visible = -1;
        }
        do
        {
            Object[num3].Visible = 1;
            Object[num3].DataPtr = num2;
            Object[num3].RotateX = Object[objnumber].RotateX;
            Object[num3].RotateY = Object[objnumber].RotateY;
            Object[num3].RotateZ = Object[objnumber].RotateZ;
            Object[num3].TranslateX = Object[objnumber].TranslateX;
            Object[num3].TranslateY = Object[objnumber].TranslateY;
            Object[num3].TranslateZ = Object[objnumber].TranslateZ;
            Object[num3].Mat1 = 1.0f;
            Object[num3].Mat2 = 0.0f;
            Object[num3].Mat3 = 0.0f;
            Object[num3].Mat4 = 0.0f;
            Object[num3].Mat5 = 1.0f;
            Object[num3].Mat6 = 0.0f;
            Object[num3].Mat7 = 0.0f;
            Object[num3].Mat8 = 0.0f;
            Object[num3].Mat9 = 1.0f;
            randomnumber = (rand() - 16384) / 1000;
            Object[num3].RotateXInc = randomnumber;
            randomnumber = (rand() - 16384) / 1000;
            Object[num3].RotateYInc = randomnumber;
            randomnumber = (rand() - 16384) / 1000;
            Object[num3].RotateZInc = randomnumber;
            randomnumber = (rand() - 16384) / 800;
            Extra[num3].TranslateX = randomnumber;
            randomnumber = (rand() - 16384) / 800;
            Extra[num3].TranslateZ = randomnumber;
            randomnumber = rand() / 500 + 20;
            Extra[num3].TranslateY = randomnumber;
            if (num3 != 536)
            {
                mem[num2++].i = i;
                mem[num2++].i = i2;
                mem[num2++].i = i3;
                mem[num2++].i = i4;
                mem[num2++].i = i5;
            }
            for (num6 = 0; num6 < pcount; num6++)
            {
                num4 = mem[num].i;
                if (num4 == 67109376)
                {
                    i = num4;
                    i2 = mem[num + 1].i;
                }
                if (num4 == 134218496)
                {
                    i3 = num4;
                    i4 = mem[num + 1].i;
                    i5 = mem[num + 2].i;
                }
                if (num4 != 1)
                {
                    num5 = mem[num].i & 0xFF00;
                    num5 >>= 8;
                    for (num7 = 0; num7 < num5; num7++)
                    {
                        mem[num2++] = mem[num++];
                    }
                }
                else
                {
                    num6 = 999;
                    mem[num2++].i = 1;
                }
            }
            if (num6 < 999)
            {
                mem[num2++].i = 1;
            }
            num3++;
        }
        while (mem[num].i != 1 && num3 < 649);
    }

void Bh2Engine::ChangeColor(int obj, int newcolor)
    {
        int num = 0;
        int num2 = 0;
        int num3 = 0;
        num = Object[obj].DataPtr;
        do
        {
            num2 = mem[num].i;
            if (num2 == 67109376)
            {
                mem[num + 1].i = newcolor;
                num3 = 1;
            }
            if (num2 == 1)
            {
                num3 = 1;
            }
            num2 = mem[num].i & 0xFF00;
            if (num2 == 0)
            {
                num3 = 1;
            }
            num2 >>= 8;
            num += num2;
        }
        while (num3 == 0);
    }

int Bh2Engine::Intersection(int obj, int shp, float tx, float ty, float tz, float vx, float vy, float vz, float z)
    {
        int num = 0;
        int num2 = 0;
        int num3 = 0;
        int num4 = 0;
        int num5 = 0;
        int num6 = 0;
        int result = -1;
        int num7 = -1;
        int num8 = 0;
        float num9 = 0.0f;
        float num10 = 0.0f;
        float num11 = 0.0f;
        float num12 = 0.0f;
        float num13 = 0.0f;
        float num14 = 0.0f;
        float num15 = 0.0f;
        float num16 = 0.0f;
        float num17 = 0.0f;
        float num18 = -32768.0f;
        float num19 = 0.0f;
        float num20 = 0.0f;
        auto& array = intersectV;
        float num21 = 0.0f;
        float num22 = 0.0f;
        float num23 = 0.0f;
        float num24 = 0.0f;
        float num25 = 0.0f;
        float num26 = 0.0f;
        float num27 = 0.0f;
        float num28 = 0.0f;
        float num29 = 0.0f;
        float num30 = 0.0f;
        float num31 = 0.0f;
        float num32 = 0.0f;
        float num33 = 0.0f;
        float num34 = 0.0f;
        float num35 = 0.0f;
        float num36 = 0.0f;
        float num37 = 0.0f;
        float num38 = 0.0f;
        float num39 = 0.0f;
        float num40 = 0.0f;
        float num41 = 0.0f;
        float num42 = 0.0f;
        float num43 = 0.0f;
        float num44 = 0.0f;
        float num45 = 0.0f;
        float num46 = 0.0f;
        float num47 = 0.0f;
        float num48 = 0.0f;
        float num49 = 0.0f;
        float num50 = 0.0f;
        float num51 = 0.0f;
        float num52 = 0.0f;
        float num53 = 0.0f;
        float num54 = 0.0f;
        float num55 = 0.0f;
        float num56 = 0.0f;
        z = 0.0f - z;
        num31 = sqrt(vx * vx + vz * vz);
        num31 = vz / num31;
        num10 = acos(0.0f - num31);
        if (vx < 0.0f)
        {
            num10 = 0.0f - num10;
        }
        num9 = asin(0.0f - vy);
        float num57 = cos(num9);
        num55 = sin(num9);
        num54 = cos(num10);
        num56 = sin(num10);
        num43 = num54;
        num44 = num55 * num56;
        num45 = (0.0f - num57) * num56;
        num46 = 0.0f;
        num47 = num57;
        num48 = num55;
        num49 = num56;
        num50 = (0.0f - num54) * num55;
        num51 = num57 * num54;
        float num58 = Object[obj].Mat10 - tx;
        num52 = Object[obj].Mat11 - ty;
        num53 = Object[obj].Mat12 - tz;
        num31 = Object[obj].Mat1 * num43 + Object[obj].Mat2 * num46 + Object[obj].Mat3 * num49;
        num32 = Object[obj].Mat1 * num44 + Object[obj].Mat2 * num47 + Object[obj].Mat3 * num50;
        num33 = Object[obj].Mat1 * num45 + Object[obj].Mat2 * num48 + Object[obj].Mat3 * num51;
        num34 = Object[obj].Mat4 * num43 + Object[obj].Mat5 * num46 + Object[obj].Mat6 * num49;
        num35 = Object[obj].Mat4 * num44 + Object[obj].Mat5 * num47 + Object[obj].Mat6 * num50;
        num36 = Object[obj].Mat4 * num45 + Object[obj].Mat5 * num48 + Object[obj].Mat6 * num51;
        num37 = Object[obj].Mat7 * num43 + Object[obj].Mat8 * num46 + Object[obj].Mat9 * num49;
        num38 = Object[obj].Mat7 * num44 + Object[obj].Mat8 * num47 + Object[obj].Mat9 * num50;
        num39 = Object[obj].Mat7 * num45 + Object[obj].Mat8 * num48 + Object[obj].Mat9 * num51;
        num40 = num58 * num43 + num52 * num46 + num53 * num49;
        num41 = num58 * num44 + num52 * num47 + num53 * num50;
        num42 = num58 * num45 + num52 * num48 + num53 * num51;
        num4 = shape[shp];
        do
        {
            num2 = mem[num4++].i;
            if (num2 == 0)
            {
                num3 = 1;
            }
            if (num2 == 1)
            {
                num3 = 1;
            }
            if (num2 == 2)
            {
                num7++;
            }
            if (num2 < 3)
            {
                continue;
            }
            num21 = 9999.0f;
            num22 = -9999.0f;
            num23 = 9999.0f;
            num24 = -9999.0f;
            num25 = 9999.0f;
            num26 = -9999.0f;
            num8 = num4;
            for (num = 0; num < num2; num++)
            {
                num9 = mem[num8++].f;
                num10 = mem[num8++].f;
                num11 = mem[num8++].f;
                array[num][0] = num9 * num31 + num10 * num34 + num11 * num37 + num40;
                array[num][1] = num9 * num32 + num10 * num35 + num11 * num38 + num41;
                array[num][2] = num9 * num33 + num10 * num36 + num11 * num39 + num42;
                if (array[num][0] < num21)
                {
                    num21 = array[num][0];
                }
                if (array[num][0] > num22)
                {
                    num22 = array[num][0];
                }
                if (array[num][1] < num23)
                {
                    num23 = array[num][1];
                }
                if (array[num][1] > num24)
                {
                    num24 = array[num][1];
                }
                if (array[num][2] < num25)
                {
                    num25 = array[num][2];
                }
                if (array[num][2] > num26)
                {
                    num26 = array[num][2];
                }
            }
            array[num2][0] = array[0][0];
            array[num2][1] = array[0][1];
            array[num2][2] = array[0][2];
            num4 = num8;
            if (!(num21 <= 0.0f) || !(num22 >= 0.0f) || !(num23 <= 0.0f) || !(num24 >= 0.0f) || !(num25 < 0.0f) || !(num26 > z))
            {
                continue;
            }
            num5 = 0;
            num6 = 0;
            for (num = 0; num < num2; num++)
            {
                num12 = array[num][0];
                num13 = array[num + 1][0];
                num14 = array[num][1];
                num15 = array[num + 1][1];
                num16 = array[num][2];
                num17 = array[num + 1][2];
                if (num14 > num15)
                {
                    num9 = num12;
                    num12 = num13;
                    num13 = num9;
                    num10 = num14;
                    num14 = num15;
                    num15 = num10;
                    num11 = num16;
                    num16 = num17;
                    num17 = num11;
                }
                if (0.0f >= num14 && 0.0f <= num15 && num14 != num15)
                {
                    num19 = (num13 - num12) / (num15 - num14);
                    num20 = (num17 - num16) / (num15 - num14);
                    num10 = 0.0f - num14;
                    num9 = num10 * num19 + num12;
                    num11 = num10 * num20 + num16;
                    if (0.0f < num9)
                    {
                        num27 = num9;
                        num29 = num11;
                        num5++;
                    }
                    if (0.0f > num9)
                    {
                        num28 = num9;
                        num30 = num11;
                        num6++;
                    }
                }
            }
            if (num5 >= 1 && num6 >= 1)
            {
                num20 = ((num28 == num27) ? 0.0f : ((num30 - num29) / (num28 - num27)));
                num9 = 0.0f - num27;
                num11 = num9 * num20 + num29;
                if (num11 > z && num11 > num18 && num11 < 0.0f)
                {
                    num18 = num11;
                    result = num7;
                }
            }
        }
        while (num3 == 0);
        globalz = num18;
        return result;
    }

int Bh2Engine::IntersectSoldiers(float tx, float ty, float tz, float vx, float vy, float vz, float z)
    {
        int num = 0;
        int result = -1;
        float num2 = 0.0f;
        float num3 = 0.0f;
        float num4 = 0.0f;
        float num5 = 0.0f;
        float num6 = 0.0f;
        float num7 = 0.0f;
        float num8 = 0.0f;
        float num9 = 0.0f;
        float num10 = 0.0f;
        float num11 = 0.0f;
        float num12 = 0.0f;
        float num13 = 0.0f;
        float num14 = 0.0f;
        float num15 = 0.0f;
        float num16 = 0.0f;
        float num17 = 0.0f;
        float num18 = 0.0f;
        float num19 = 0.0f;
        z = 0.0f - z;
        num7 = sqrt(vx * vx + vz * vz);
        num7 = vz / num7;
        num2 = acos(0.0f - num7);
        if (vx < 0.0f)
        {
            num2 = 0.0f - num2;
        }
        float a = asin(0.0f - vy);
        num16 = cos(a);
        num18 = sin(a);
        num17 = cos(num2);
        num19 = sin(num2);
        num8 = num17;
        num9 = num18 * num19;
        num10 = (0.0f - num16) * num19;
        num11 = num16;
        num12 = num18;
        num13 = num19;
        num14 = (0.0f - num17) * num18;
        num15 = num16 * num17;
        for (num = 358; num <= 453; num++)
        {
            if (Object[num].Visible == 1 && Extra[num].Mode >= 2)
            {
                float num20 = Object[num].TranslateX - tx;
                num2 = Object[num].TranslateY - ty;
                num3 = Object[num].TranslateZ - tz;
                num4 = num20 * num8 + num3 * num13;
                num5 = num20 * num9 + num2 * num11 + num3 * num14;
                num6 = num20 * num10 + num2 * num12 + num3 * num15;
                if (fabs(num4) < 30.0f && num6 < 0.0f && num6 > -500.0f && num5 < -10.0f && num5 > -130.0f)
                {
                    result = num;
                    num = 999;
                }
            }
        }
        return result;
    }

void Bh2Engine::SoundManager()
    {
        int num = 0;
        int num2 = 0;
        int num3 = 0;
        int num4 = 0;
        int num5 = 0;
        num5 = 999999;
        for (num = 37; num <= 48; num++)
        {
            if (Object[num].Visible == 1 && Extra[num].Mode != 0)
            {
                num2 = (int)fabs(Object[num].TranslateX);
                num3 = (int)fabs(Object[num].TranslateZ);
                num4 = ((num2 <= num3) ? num3 : num2);
                if (num4 < num5)
                {
                    num5 = num4;
                }
            }
        }
        if (num5 > 6500)
        {
            IDirectSoundBuffer_GetStatus(DSndBuf[20], SndStatus);
            if (SndStatus != 0)
            {
                IDirectSoundBuffer_Stop(DSndBuf[20]);
            }
        }
        else
        {
            IDirectSoundBuffer_SetVolume(DSndBuf[20], -num5);
            IDirectSoundBuffer_GetStatus(DSndBuf[20], SndStatus);
            if (SndStatus == 0)
            {
                IDirectSoundBuffer_Play(DSndBuf[20], 0, 0, 1);
            }
        }
        num5 = 999999;
        for (num = 73; num <= 84; num++)
        {
            if (Object[num].Visible == 1 && Extra[num].Mode != 0)
            {
                num2 = (int)fabs(Object[num].TranslateX);
                num3 = (int)fabs(Object[num].TranslateZ);
                num4 = ((num2 <= num3) ? num3 : num2);
                if (num4 < num5)
                {
                    num5 = num4;
                }
            }
        }
        if (num5 > 6500)
        {
            IDirectSoundBuffer_GetStatus(DSndBuf[21], SndStatus);
            if (SndStatus != 0)
            {
                IDirectSoundBuffer_Stop(DSndBuf[21]);
            }
        }
        else
        {
            IDirectSoundBuffer_SetVolume(DSndBuf[21], -num5);
            IDirectSoundBuffer_GetStatus(DSndBuf[21], SndStatus);
            if (SndStatus == 0)
            {
                IDirectSoundBuffer_Play(DSndBuf[21], 0, 0, 1);
            }
        }
        num5 = 999999;
        for (num = 117; num <= 132; num++)
        {
            if (Object[num].Visible == 1)
            {
                num2 = (int)fabs(Object[num].TranslateX);
                num3 = (int)fabs(Object[num].TranslateZ);
                num4 = ((num2 <= num3) ? num3 : num2);
                if (num4 < num5)
                {
                    num5 = num4;
                }
            }
        }
        if (num5 > 30000)
        {
            IDirectSoundBuffer_GetStatus(DSndBuf[22], SndStatus);
            if (SndStatus != 0)
            {
                IDirectSoundBuffer_Stop(DSndBuf[22]);
            }
        }
        else
        {
            IDirectSoundBuffer_SetVolume(DSndBuf[22], -num5 >> 3);
            IDirectSoundBuffer_GetStatus(DSndBuf[22], SndStatus);
            if (SndStatus == 0)
            {
                IDirectSoundBuffer_Play(DSndBuf[22], 0, 0, 1);
            }
        }
        num5 = 999999;
        for (num = 133; num <= 141; num++)
        {
            if (Object[num].Visible == 1)
            {
                num2 = (int)fabs(Object[num].TranslateX);
                num3 = (int)fabs(Object[num].TranslateZ);
                num4 = ((num2 <= num3) ? num3 : num2);
                if (num4 < num5)
                {
                    num5 = num4;
                }
            }
        }
        if (num5 > 18000)
        {
            IDirectSoundBuffer_GetStatus(DSndBuf[23], SndStatus);
            if (SndStatus != 0)
            {
                IDirectSoundBuffer_Stop(DSndBuf[23]);
            }
        }
        else
        {
            IDirectSoundBuffer_SetVolume(DSndBuf[23], -(num5 >> 2));
            IDirectSoundBuffer_GetStatus(DSndBuf[23], SndStatus);
            if (SndStatus == 0)
            {
                IDirectSoundBuffer_Play(DSndBuf[23], 0, 0, 1);
            }
        }
        num5 = 999999;
        for (num = 142; num <= 153; num++)
        {
            if (Object[num].Visible == 1)
            {
                num2 = (int)fabs(Object[num].TranslateX);
                num3 = (int)fabs(Object[num].TranslateZ);
                num4 = ((num2 <= num3) ? num3 : num2);
                if (num4 < num5)
                {
                    num5 = num4;
                }
            }
        }
        if (num5 > 18000)
        {
            IDirectSoundBuffer_GetStatus(DSndBuf[24], SndStatus);
            if (SndStatus != 0)
            {
                IDirectSoundBuffer_Stop(DSndBuf[24]);
            }
        }
        else
        {
            IDirectSoundBuffer_SetVolume(DSndBuf[24], -(num5 >> 2));
            IDirectSoundBuffer_GetStatus(DSndBuf[24], SndStatus);
            if (SndStatus == 0)
            {
                IDirectSoundBuffer_Play(DSndBuf[24], 0, 0, 1);
            }
        }
        num5 = 999999;
        for (num = 178; num <= 185; num++)
        {
            if (Object[num].Visible == 1)
            {
                num2 = (int)fabs(Object[num].TranslateX);
                num3 = (int)fabs(Object[num].TranslateZ);
                num4 = ((num2 <= num3) ? num3 : num2);
                if (num4 < num5)
                {
                    num5 = num4;
                }
            }
        }
        if (num5 > 18000)
        {
            IDirectSoundBuffer_GetStatus(DSndBuf[25], SndStatus);
            if (SndStatus != 0)
            {
                IDirectSoundBuffer_Stop(DSndBuf[25]);
            }
        }
        else
        {
            IDirectSoundBuffer_SetVolume(DSndBuf[25], -(num5 >> 2));
            IDirectSoundBuffer_GetStatus(DSndBuf[25], SndStatus);
            if (SndStatus == 0)
            {
                IDirectSoundBuffer_Play(DSndBuf[25], 0, 0, 1);
            }
        }
        num5 = 999999;
        for (num = 210; num <= 217; num++)
        {
            if (Object[num].Visible == 1)
            {
                num2 = (int)fabs(Object[num].TranslateX);
                num3 = (int)fabs(Object[num].TranslateZ);
                num4 = ((num2 <= num3) ? num3 : num2);
                if (num4 < num5)
                {
                    num5 = num4;
                }
            }
        }
        if (num5 > 30000)
        {
            IDirectSoundBuffer_GetStatus(DSndBuf[26], SndStatus);
            if (SndStatus != 0)
            {
                IDirectSoundBuffer_Stop(DSndBuf[26]);
            }
            return;
        }
        IDirectSoundBuffer_SetVolume(DSndBuf[26], -(num5 >> 3));
        IDirectSoundBuffer_GetStatus(DSndBuf[26], SndStatus);
        if (SndStatus == 0)
        {
            IDirectSoundBuffer_Play(DSndBuf[26], 0, 0, 1);
        }
    }

void Bh2Engine::BarDisplay()
    {
        float num = 0.0f;
        float num2 = 480.0f;
        int scolor = 0;
        Hud.clear();
        if (train == 1)
        {
            damage = 100;
        }
        float num3 = windowsize >> 1;
        Rect(4.0f, 4.0f, 108.0f, 22.0f, 0);
        Rect(528.0f + sxoff, 4.0f, 108.0f, 22.0f, 0);
        Rect(4.0f, 454.0f + syoff, 108.0f, 22.0f, 0);
        Rect(num3 - 44.0f, 4.0f, 88.0f, 22.0f, 64);
        if (percentage < 0.0f)
        {
            percentage = 0.0f;
        }
        if (damage > 50)
        {
            scolor = 32768;
        }
        if (damage < 26)
        {
            scolor = 16711680;
            Object[1].Visible = 0;
        }
        if (damage >= 26 && damage <= 50)
        {
            scolor = 10522624;
        }
        if (damage > 0)
        {
            Rect(8.0f, 8.0f, damage, 14.0f, scolor);
        }
        num = percentage / strength * 100.0f;
        if (num > 0.0f)
        {
            Rect(532.0f + sxoff, 8.0f, num, 14.0f, 16728064);
        }
        if (gunmode == 0)
        {
            num = (float)bullets / 500.0f * 100.0f;
        }
        if (gunmode == 1)
        {
            num = (float)rounds / 20.0f * 100.0f;
        }
        if (gunmode == 2)
        {
            num = (float)clip / 15.0f * 100.0f;
        }
        if (num > 50.0f)
        {
            scolor = 32768;
        }
        if (num < 26.0f)
        {
            scolor = 16711680;
        }
        if (num >= 26.0f && num <= 50.0f)
        {
            scolor = 10522624;
        }
        if (num > 0.0f)
        {
            Rect(8.0f, 458.0f + syoff, num, 14.0f, scolor);
        }
        if (daytime == 0 && flares > 0)
        {
            Rect(116.0f, 454.0f + syoff, 88.0f, 22.0f, 0);
            num = (float)flares / 20.0f * 80.0f;
            if (num > 40.0f)
            {
                scolor = 32768;
            }
            if (num < 21.0f)
            {
                scolor = 16711680;
            }
            if (num >= 21.0f && num <= 40.0f)
            {
                scolor = 10522624;
            }
            if (num > 0.0f)
            {
                Rect(120.0f, 458.0f + syoff, num, 14.0f, scolor);
            }
        }
        if (missiles > 0 || artillery > 0 || bombers > 0 || damage <= 0 || percentage <= 0.0001f)
        {
            if (windowsize == 640)
            {
                num2 = 480.0f;
            }
            if (windowsize == 800)
            {
                num2 = 600.0f;
            }
            if (windowsize == 1024)
            {
                num2 = 768.0f;
            }
            if (missiles > 0)
            {
                Icon(0, num3 - 20.0f, 446.0f + syoff);
                int num4 = missiles;
                if (launcher1 == 1)
                {
                    num4--;
                }
                if (launcher2 == 1)
                {
                    num4--;
                }
                if (num4 > 0 && launcher1 == 0 && Object[470].Visible == 0)
                {
                    launcher1 = 1;
                    num4--;
                }
                if (num4 > 0 && launcher2 == 0 && Object[471].Visible == 0)
                {
                    launcher2 = 1;
                    num4--;
                }
                if (launcher1 == 1)
                {
                    Icon(1, num3 - 18.0f, 446.0f + syoff);
                }
                if (launcher2 == 1)
                {
                    Icon(1, num3 + 10.0f, 446.0f + syoff);
                }
                if (num4 > 0)
                {
                    num = num3 + 32.0f;
                    for (int i = 0; i < num4; i++)
                    {
                        Icon(1, num, 446.0f + syoff);
                        num += 12.0f;
                    }
                }
            }
            if (bombers > 0)
            {
                Icon(4, num3 - 96.0f, 446.0f + syoff);
            }
            if (percentage < 0.0001f)
            {
                Icon(5, num3 - 64.0f, num2 * 0.5f - 16.0f);
            }
            if (damage <= 0)
            {
                Icon(6, num3 - 128.0f, num2 * 0.5f - 24.0f);
            }
        }
        if (percentage < 0.0001f)
        {
            freezegun = 1;
            mousestate = 0;
            if (--framedelay == 0)
            {
                level++;
                ReadLevel();
                InitPS1();
                LevelsAdvanced++;
            }
        }
        if (damage <= 0)
        {
            damage = 0;
            freezegun = 1;
            if (--framedelay == 0)
            {
                gamestatus = 0;
            }
        }
        TextDisplay();
    }

void Bh2Engine::TextDisplay()
    {
        int num = (int)sxoff;
        int num2 = (int)syoff;
        Text(34, 7, 14737632, "SHIELD");
        Text(556 + num, 7, 14737632, "ENEMY");
        Text(24, 457 + num2, 14737632, "AMMO");
        Text(286 + (num >> 1), 7, 1056992, std::string("Level  ") + std::to_string(level));
        std::string s;
        if (gunmode == 0)
        {
            s = std::to_string(bullets);
        }
        if (gunmode == 1)
        {
            s = std::to_string(rounds);
        }
        if (gunmode == 2)
        {
            s = std::to_string(clip);
        }
        if (gunmode <= 2)
        {
            Text(72, 457 + num2, 14737632, s);
        }
        if (daytime == 0 && flares > 0)
        {
            Text(124, 457 + num2, 14737632, std::string("FLARES ") + std::to_string(flares));
        }
    }

void Bh2Engine::ReadShapes()
    {
        int value = 0;
        int num = 1;
        int num2 = 0;
        float value2 = 0.0f;
        float value3 = 0.0f;
        float value4 = 0.0f;
        float value5 = 0.0f;
        float value6 = 0.0f;
        float value7 = 0.0f;
        float value8 = 0.0f;
        memptr = (polylist1 = 8192);
        std::vector<uint8_t> _shapeBytes;
    ReadFile("ShapeData", _shapeBytes);
    Bh2Scanner bh2Scanner(_shapeBytes);
        do
        {
            std::string text = bh2Scanner.Word();
            if (text.empty())
            {
                LoadDiagnostics.push_back("ShapeData ended without End.");
                mem[memptr++].i = 0;
                break;
            }
            if (text == "P")
            {
                bh2Scanner.Int(value);
                mem[memptr++].i = value;
                for (int i = 0; i < value; i++)
                {
                    bh2Scanner.Float(value2);
                    bh2Scanner.Float(value3);
                    bh2Scanner.Float(value4);
                    mem[memptr++].f = value2 * value8 + value5;
                    mem[memptr++].f = value3 * value8 + value6;
                    mem[memptr++].f = value4 * value8 + value7;
                }
            }
            if (text == "Object")
            {
                if (num2 < 10)
                {
                    shape[num2] = memptr;
                }
                num2++;
                value8 = 1.0f;
                value5 = 0.0f;
                value6 = 0.0f;
                value7 = 0.0f;
            }
            if (text == "Part")
            {
                mem[memptr++].i = 2;
            }
            if (text == "ObjectEnd")
            {
                mem[memptr++].i = 1;
            }
            if (text == "End")
            {
                mem[memptr++].i = 0;
                num = 0;
            }
            if (text == "Scale")
            {
                bh2Scanner.Float(value8);
            }
            if (text == "Translate")
            {
                bh2Scanner.Float(value5);
                bh2Scanner.Float(value6);
                bh2Scanner.Float(value7);
            }
        }
        while (num != 0);
        polylist2 = memptr;
    }

void Bh2Engine::ResetObjectRecord(int number)
    {
        ObjectInfo& obj = Object[number];
        obj.Visible = 1;
        obj.DataPtr = memptr;
        obj.DataPtrBackup = obj.DataPtr;
        obj.RotateX = 0.0f;
        obj.RotateY = 0.0f;
        obj.RotateZ = 0.0f;
        obj.TranslateX = 0.0f;
        obj.TranslateY = 0.0f;
        obj.TranslateZ = 0.0f;
        obj.Mat1 = 1.0f;
        obj.Mat2 = 0.0f;
        obj.Mat3 = 0.0f;
        obj.Mat4 = 0.0f;
        obj.Mat5 = 1.0f;
        obj.Mat6 = 0.0f;
        obj.Mat7 = 0.0f;
        obj.Mat8 = 0.0f;
        obj.Mat9 = 1.0f;
        obj.Mat10 = 0.0f;
        obj.Mat11 = 0.0f;
        obj.Mat12 = 0.0f;
        obj.RotateXInc = 0.0f;
        obj.RotateYInc = 0.0f;
        obj.RotateZInc = 0.0f;
        obj.VectorX = 0.0f;
        obj.VectorY = 0.0f;
        obj.VectorZ = 0.0f;
        obj.LightMask = 0;
    }

void Bh2Engine::Read3D()
    {
        int num = 0;
        int value = 0;
        int value2 = 0;
        int value3 = 0;
        int value4 = 0;
        int value5 = 0;
        int value6 = 0;
        int value7 = 0;
        int value8 = 0;
        int value9 = 0;
        int value10 = 0;
        int value11 = 0;
        int value12 = 0;
        int value13 = 0;
        int value14 = 0;
        int value15 = 0;
        int value16 = 0;
        int num2 = 1;
        int num3 = 0;
        int value17 = 0;
        int value18 = 0;
        float value19 = 0.0f;
        float value20 = 0.0f;
        float value21 = 0.0f;
        float value22 = 0.0f;
        float value23 = 0.0f;
        float value24 = 0.0f;
        float value25 = 0.0f;
        float value26 = 0.0f;
        float value27 = 0.0f;
        float value28 = 0.0f;
        float value29 = 0.0f;
        float num4 = 1.0f;
        float value30 = 1.0f;
        float value31 = 0.0f;
        float value32 = 0.0f;
        float value33 = 0.0f;
        float value34 = 0.0f;
        float value35 = 0.0f;
        float value36 = 0.0f;
        std::vector<uint8_t> array;
        if (ReadFile("HMap1501x1501.hmap", array))
        {
            std::memcpy(hmap.data(), array.data(), std::min<size_t>(2253001, array.size()));
        }
        std::vector<uint8_t> array2;
        if (ReadFile("MMap1501x1501.mmap", array2))
        {
            std::memcpy(mmap.data(), array2.data(), std::min<size_t>(2253001, array2.size()));
        }
        std::vector<uint8_t> _geoBytes;
        ReadFile("Geometry.3D", _geoBytes);
        Bh2Scanner bh2Scanner(_geoBytes);
        do
        {
            std::string text = bh2Scanner.Word();
            if (text.empty())
            {
                LoadDiagnostics.push_back("Geometry.3D ended without End.");
                mem[memptr++].i = 0;
                break;
            }
            switch (fnv1a(text))
            {
            case fnv1a("Polygon"):
                polycount++;
                bh2Scanner.Int(value3);
                if (num == 335544320)
                {
                    mem[memptr++].i = num | (value3 * 4 + 1 << 8) | value3;
                    int num11 = memptr;
                    int num12 = memptr + value3 * 3;
                    for (int i = 0; i < value3; i++)
                    {
                        bh2Scanner.Float(value19);
                        bh2Scanner.Float(value20);
                        bh2Scanner.Float(value21);
                        bh2Scanner.Float(value27);
                        mem[num11++].f = value19 * num4;
                        mem[num11++].f = value20 * num4;
                        mem[num11++].f = value21 * num4;
                        mem[num12++].f = value27 / 255.0f;
                    }
                    memptr = num12;
                    break;
                }
                if (num == 402653184)
                {
                    mem[memptr++].i = num | (value3 * 6 + 1 << 8) | value3;
                    int num13 = memptr;
                    int num14 = memptr + value3 * 3;
                    for (int i = 0; i < value3; i++)
                    {
                        bh2Scanner.Float(value19);
                        bh2Scanner.Float(value20);
                        bh2Scanner.Float(value21);
                        bh2Scanner.Float(value22);
                        bh2Scanner.Float(value23);
                        bh2Scanner.Float(value24);
                        float num8 = 1.0f / sqrt(value22 * value22 + value23 * value23 + value24 * value24);
                        mem[num13++].f = value19 * num4;
                        mem[num13++].f = value20 * num4;
                        mem[num13++].f = value21 * num4;
                        mem[num14++].f = value22 * num8;
                        mem[num14++].f = value23 * num8;
                        mem[num14++].f = value24 * num8;
                    }
                    memptr = num14;
                    break;
                }
                if (num == 469762048)
                {
                    mem[memptr++].i = num | (value3 * 3 + 1 << 8) | value3;
                    for (int i = 0; i < value3; i++)
                    {
                        bh2Scanner.Float(value19);
                        bh2Scanner.Float(value20);
                        bh2Scanner.Float(value21);
                        mem[memptr++].f = value19 * num4;
                        mem[memptr++].f = value20 * num4;
                        mem[memptr++].f = value21 * num4;
                    }
                    break;
                }
                if (num == 536870912 || num == 536936448 || num == 671088640)
                {
                    mem[memptr++].i = num | (value3 * 6 + 1 << 8) | value3;
                    int num15 = memptr;
                    int num16 = memptr + value3 * 3;
                    for (int i = 0; i < value3; i++)
                    {
                        bh2Scanner.Float(value19);
                        bh2Scanner.Float(value20);
                        bh2Scanner.Float(value21);
                        bh2Scanner.Float(value27);
                        bh2Scanner.Float(value25);
                        bh2Scanner.Float(value26);
                        mem[num15++].f = value19 * num4;
                        mem[num15++].f = value20 * num4;
                        mem[num15++].f = value21 * num4;
                        mem[num16++].f = value27 / 255.0f;
                        mem[num16++].f = value25 / value30;
                        mem[num16++].f = value26 / value30;
                    }
                    memptr = num16;
                    break;
                }
                if (num == 603979776 || num == 872415232)
                {
                    mem[memptr++].i = num | (value3 * 8 + 1 << 8) | value3;
                    int num17 = memptr;
                    int num18 = memptr + value3 * 3;
                    for (int i = 0; i < value3; i++)
                    {
                        bh2Scanner.Float(value19);
                        bh2Scanner.Float(value20);
                        bh2Scanner.Float(value21);
                        bh2Scanner.Float(value22);
                        bh2Scanner.Float(value23);
                        bh2Scanner.Float(value24);
                        bh2Scanner.Float(value25);
                        bh2Scanner.Float(value26);
                        float num8 = 1.0f / sqrt(value22 * value22 + value23 * value23 + value24 * value24);
                        mem[num17++].f = value19 * num4;
                        mem[num17++].f = value20 * num4;
                        mem[num17++].f = value21 * num4;
                        mem[num18++].f = value22 * num8;
                        mem[num18++].f = value23 * num8;
                        mem[num18++].f = value24 * num8;
                        mem[num18++].f = value25 / value30;
                        mem[num18++].f = value26 / value30;
                    }
                    memptr = num18;
                    break;
                }
                if (num >= 738197504 && num <= 805306368)
                {
                    mem[memptr++].i = num | (value3 * 6 + 1 << 8) | value3;
                    int num19 = memptr;
                    int num20 = memptr + value3 * 3;
                    for (int i = 0; i < value3; i++)
                    {
                        bh2Scanner.Float(value19);
                        bh2Scanner.Float(value20);
                        bh2Scanner.Float(value21);
                        bh2Scanner.Float(value22);
                        bh2Scanner.Float(value23);
                        bh2Scanner.Float(value24);
                        float num8 = 0.5f / sqrt(value22 * value22 + value23 * value23 + value24 * value24);
                        mem[num19++].f = value19 * num4;
                        mem[num19++].f = value20 * num4;
                        mem[num19++].f = value21 * num4;
                        mem[num20++].f = value22 * num8;
                        mem[num20++].f = value23 * num8;
                        mem[num20++].f = value24 * num8;
                    }
                    memptr = num20;
                    break;
                }
                switch (num)
                {
                case 268435456:
                {
                    mem[memptr++].i = num | (value3 * 3 + 1 << 8) | value3;
                    for (int i = 0; i < value3; i++)
                    {
                        bh2Scanner.Float(value19);
                        bh2Scanner.Float(value20);
                        bh2Scanner.Float(value21);
                        mem[memptr++].f = value19 * num4;
                        mem[memptr++].f = value20 * num4;
                        mem[memptr++].f = value21 * num4;
                    }
                    break;
                }
                case INT32_MIN:
                {
                    mem[memptr++].i = 0x18000000 | (value3 * 6 + 1 << 8) | value3;
                    int num23 = memptr;
                    int num24 = memptr + value3 * 3;
                    for (int i = 0; i < value3; i++)
                    {
                        bh2Scanner.Float(value19);
                        bh2Scanner.Float(value20);
                        bh2Scanner.Float(value21);
                        bh2Scanner.Float(value22);
                        bh2Scanner.Float(value23);
                        bh2Scanner.Float(value24);
                        bh2Scanner.Int(value7);
                        bh2Scanner.Int(value8);
                        float num8 = 1.0f / sqrt(value22 * value22 + value23 * value23 + value24 * value24);
                        mem[num23++].f = value19 * num4;
                        mem[num23++].f = value20 * num4;
                        mem[num23++].f = value21 * num4;
                        mem[num24++].f = value22 * num8;
                        mem[num24++].f = value23 * num8;
                        mem[num24++].f = value24 * num8;
                    }
                    memptr = num24;
                    break;
                }
                case -1879048192:
                {
                    mem[memptr++].i = 0x24000000 | (value3 * 8 + 1 << 8) | value3;
                    int num21 = memptr;
                    int num22 = memptr + value3 * 3;
                    for (int i = 0; i < value3; i++)
                    {
                        bh2Scanner.Float(value19);
                        bh2Scanner.Float(value20);
                        bh2Scanner.Float(value21);
                        bh2Scanner.Float(value22);
                        bh2Scanner.Float(value23);
                        bh2Scanner.Float(value24);
                        bh2Scanner.Float(value25);
                        bh2Scanner.Float(value26);
                        float num8 = 1.0f / sqrt(value22 * value22 + value23 * value23 + value24 * value24);
                        mem[num21++].f = value19 * num4;
                        mem[num21++].f = value20 * num4;
                        mem[num21++].f = value21 * num4;
                        mem[num22++].f = value22 * num8;
                        mem[num22++].f = value23 * num8;
                        mem[num22++].f = value24 * num8;
                        mem[num22++].f = (value25 + value34) / value35;
                        mem[num22++].f = value26 / value36;
                    }
                    memptr = num22;
                    break;
                }
                }
                break;
            case fnv1a("PolyType"):
            {
                std::string text4 = bh2Scanner.Word();
                if (text4 == "BoundingVol")
                {
                    num = 268435456;
                }
                if (text4 == "Smooth")
                {
                    num = 335544320;
                }
                if (text4 == "SmoothL")
                {
                    num = 402653184;
                }
                if (text4 == "Vertices")
                {
                    num = 469762048;
                }
                if (text4 == "Textured")
                {
                    num = 536870912;
                }
                if (text4 == "TexturedL")
                {
                    num = 603979776;
                }
                if (text4 == "Reflected")
                {
                    num = 738197504;
                }
                if (text4 == "ReflectedL")
                {
                    num = 805306368;
                }
                if (text4 == "TxtrAlpha")
                {
                    num = 536936448;
                }
                if (text4 == "SortTxtr")
                {
                    num = 671088640;
                }
                if (text4 == "ConvertTexturedL")
                {
                    num = -1879048192;
                }
                break;
            }
            case fnv1a("Color"):
                bh2Scanner.Int(value4);
                bh2Scanner.Int(value5);
                bh2Scanner.Int(value6);
                mem[memptr++].i = 67109376;
                mem[memptr++].i = (value4 << 16) | (value5 << 8) | value6;
                break;
            case fnv1a("SetTexture"):
                bh2Scanner.Int(value10);
                bh2Scanner.Int(value16);
                bh2Scanner.Int(value);
                mem[memptr++].i = 134218496;
                mem[memptr++].i = (value10 << 16) | value16;
                mem[memptr++].i = value;
                break;
            case fnv1a("SetTextureInc"):
                bh2Scanner.Int(value16);
                bh2Scanner.Int(value);
                value10++;
                mem[memptr++].i = 134218496;
                mem[memptr++].i = (value10 << 16) | value16;
                mem[memptr++].i = value;
                break;
            case fnv1a("DisableTexture"):
                mem[memptr++].i = 134218496;
                mem[memptr++].i = 0;
                mem[memptr++].i = 0;
                break;
            case fnv1a("RenderState"):
                bh2Scanner.Int(value);
                bh2Scanner.Int(value2);
                mem[memptr++].i = 201327104;
                mem[memptr++].i = (value << 8) | value2;
                break;
            case fnv1a("ZBufferOn"):
                mem[memptr++].i = 201327104;
                mem[memptr++].i = 1793;
                break;
            case fnv1a("ZBufferOff"):
                mem[memptr++].i = 201327104;
                mem[memptr++].i = 1792;
                break;
            case fnv1a("ZBufferWritesOn"):
                mem[memptr++].i = 201327104;
                mem[memptr++].i = 3585;
                break;
            case fnv1a("ZBufferWritesOff"):
                mem[memptr++].i = 201327104;
                mem[memptr++].i = 3584;
                break;
            case fnv1a("LightDistant"):
            {
                bh2Scanner.Int(value9);
                bh2Scanner.Float(value22);
                bh2Scanner.Float(value23);
                bh2Scanner.Float(value24);
                bh2Scanner.Float(value27);
                bh2Scanner.Float(value31);
                bh2Scanner.Float(value32);
                bh2Scanner.Float(value33);
                lightarray[value9 & 0x1F] = memptr;
                mem[memptr++].i = 1140853504;
                float num8 = 1.0f / sqrt(value22 * value22 + value23 * value23 + value24 * value24);
                mem[memptr++].f = value22 * num8;
                mem[memptr++].f = value23 * num8;
                mem[memptr++].f = value24 * num8;
                memptr += 3;
                mem[memptr++].f = value27 / 255.0f;
                mem[memptr++].f = value31;
                mem[memptr++].f = value32;
                mem[memptr++].f = value33;
                lightcount++;
                break;
            }
            case fnv1a("LightPoint"):
                bh2Scanner.Int(value9);
                bh2Scanner.Float(value19);
                bh2Scanner.Float(value20);
                bh2Scanner.Float(value21);
                bh2Scanner.Float(value28);
                bh2Scanner.Float(value27);
                bh2Scanner.Float(value31);
                bh2Scanner.Float(value32);
                bh2Scanner.Float(value33);
                lightarray[value9 & 0x1F] = memptr;
                mem[memptr++].i = 1207962624;
                mem[memptr++].f = value19;
                mem[memptr++].f = value20;
                mem[memptr++].f = value21;
                memptr += 3;
                mem[memptr++].f = 1.0f / value28;
                mem[memptr++].f = value27 / 255.0f;
                mem[memptr++].f = value31;
                mem[memptr++].f = value32;
                mem[memptr++].f = value33;
                lightcount++;
                break;
            case fnv1a("LightSpot"):
                bh2Scanner.Int(value9);
                bh2Scanner.Float(value19);
                bh2Scanner.Float(value20);
                bh2Scanner.Float(value21);
                bh2Scanner.Float(value22);
                bh2Scanner.Float(value23);
                bh2Scanner.Float(value24);
                bh2Scanner.Float(value29);
                bh2Scanner.Float(value28);
                bh2Scanner.Float(value27);
                bh2Scanner.Float(value31);
                bh2Scanner.Float(value32);
                bh2Scanner.Float(value33);
                lightarray[value9 & 0x1F] = memptr;
                mem[memptr++].i = 1275073280;
                mem[memptr++].f = value19;
                mem[memptr++].f = value20;
                mem[memptr++].f = value21;
                mem[memptr++].f = value22;
                mem[memptr++].f = value23;
                mem[memptr++].f = value24;
                memptr += 6;
                mem[memptr++].f = 1.0f / (1.0f - value29);
                mem[memptr++].f = 1.0f / value28;
                mem[memptr++].f = value27 / 255.0f;
                mem[memptr++].f = value31;
                mem[memptr++].f = value32;
                mem[memptr++].f = value33;
                lightcount++;
                break;
            case fnv1a("LightMask"):
            {
                int value37 = Object[value17].LightMask;
                bh2Scanner.Int(value37);
                Object[value17].LightMask = value37;
                break;
            }
            case fnv1a("Object"):
                bh2Scanner.Int(value17);
                num4 = 1.0f;
                ResetObjectRecord(value17);
                break;
            case fnv1a("ObjectInc"):
                value17++;
                num4 = 1.0f;
                ResetObjectRecord(value17);
                break;
            case fnv1a("Rotate"):
                bh2Scanner.Float(value19);
                bh2Scanner.Float(value20);
                bh2Scanner.Float(value21);
                Object[value17].RotateX = value19;
                Object[value17].RotateY = value20;
                Object[value17].RotateZ = value21;
                break;
            case fnv1a("Translate"):
            {
                bh2Scanner.Float(value19);
                bh2Scanner.Float(value20);
                bh2Scanner.Float(value21);
                ObjectInfo& obj2 = Object[value17];
                obj2.TranslateX = value19;
                obj2.TranslateY = value20;
                obj2.TranslateZ = value21;
                obj2.Mat10 = value19;
                obj2.Mat11 = value20;
                obj2.Mat12 = value21;
                break;
            }
            case fnv1a("RotateInc"):
                bh2Scanner.Float(value19);
                bh2Scanner.Float(value20);
                bh2Scanner.Float(value21);
                Object[value17].RotateXInc = value19;
                Object[value17].RotateYInc = value20;
                Object[value17].RotateZInc = value21;
                break;
            case fnv1a("Visible"):
                bh2Scanner.Int(value);
                Object[value17].Visible = value;
                break;
            case fnv1a("TxtrAdjust"):
                bh2Scanner.Float(value34);
                bh2Scanner.Float(value35);
                bh2Scanner.Float(value36);
                break;
            case fnv1a("TextureScale"):
                bh2Scanner.Float(value30);
                break;
            case fnv1a("Backup"):
                Object[value17].DataPtrBackup = memptr;
                break;
            case fnv1a("Instance"):
            {
                bh2Scanner.Int(value18);
                ObjectInfo& objectInfo = Object[(value18 >= 0) ? value18 : (value17 + value18)];
                ObjectInfo& obj = Object[value17];
                obj.DataPtr = objectInfo.DataPtr;
                obj.DataPtrBackup = objectInfo.DataPtrBackup;
                obj.LightMask = objectInfo.LightMask;
                obj.RotateXInc = objectInfo.RotateXInc;
                obj.RotateYInc = objectInfo.RotateYInc;
                obj.RotateZInc = objectInfo.RotateZInc;
                obj.TranslateX = objectInfo.TranslateX;
                obj.TranslateY = objectInfo.TranslateY;
                obj.TranslateZ = objectInfo.TranslateZ;
                break;
            }
            case fnv1a("InstanceBackup"):
                bh2Scanner.Int(value);
                Object[value17].DataPtrBackup = Object[value].DataPtr;
                break;
            case fnv1a("Copy"):
            {
                bh2Scanner.Int(value18);
                int num9 = ((value18 >= 0) ? Object[value18].DataPtr : Object[value17 + value18].DataPtr);
                while (mem[num9].i != 1)
                {
                    int num10 = (mem[num9].i & 0xFF00) >> 8;
                    if (num10 == 0)
                    {
                        LoadDiagnostics.push_back(std::string("Copy reached a zero-size word at object ") + std::to_string(value17) + ".");
                        break;
                    }
                    for (int i = 0; i < num10; i++)
                    {
                        mem[memptr++] = mem[num9++];
                    }
                }
                break;
            }
            case fnv1a("Link"):
                bh2Scanner.Int(value18);
                Object[value17].Parent = ((value18 >= 0) ? value18 : (value17 + value18));
                break;
            case fnv1a("ObjectEnd"):
                mem[memptr++].i = 1;
                break;
            case fnv1a("End"):
                mem[memptr++].i = 0;
                num2 = 0;
                break;
            case fnv1a("TextureMap"):
            case fnv1a("ColorKeyed"):
            {
                if (num3 == 0)
                {
                    num3 = 1;
                    mem[memptr++].i = 0;
                }
                std::string text3 = bh2Scanner.Word();
                bh2Scanner.Int(value10);
                bh2Scanner.Int(value11);
                bh2Scanner.Int(value12);
                bh2Scanner.Int(value13);
                int count = value12 * value13 * (value11 / 8);
                LoadInto(text3, 0, count);
                int txtrsurf = AddSurface(text3, value12, value13, 0, text == "ColorKeyed", 0);
                if (value10 >= 0 && value10 < 240)
                {
                    Texture[value10].txtrsurf = txtrsurf;
                }
                break;
            }
            case fnv1a("Animated"):
            case fnv1a("Film"):
            {
                bh2Scanner.Int(value15);
                std::string text2 = bh2Scanner.Word();
                bh2Scanner.Int(value14);
                bh2Scanner.Int(value11);
                bh2Scanner.Int(value12);
                bh2Scanner.Int(value13);
                bool flag = text == "Film";
                int num5 = value12 * (flag ? (value13 + 16) : value13) * 3;
                std::vector<uint8_t> data; ReadFile(text2, data);
                for (int i = 0; i < value14; i++)
                {
                    CopyPart(data, i * num5, num5);
                    int num6 = AddSurface(text2, value12, value13, i, flag, 0);
                    if (!flag)
                    {
                        if (value15 == 5 && i < (int)SBlood.size()) SBlood[i] = num6;
                        else if (value15 == 4 && i < (int)SDirtHit.size()) SDirtHit[i] = num6;
                        else if (value15 == 3 && i < (int)SFire.size()) SFire[i] = num6;
                        else if (value15 == 2 && i < (int)SExplodeA.size()) SExplodeA[i] = num6;
                        else if (value15 == 1 && i < (int)SExplodeF.size()) SExplodeF[i] = num6;
                        else if (value15 == 0 && i < (int)SExplodeV.size()) SExplodeV[i] = num6;
                    }
                    else
                    {
                        int num7 = (value15 == 1) ? (i + 207) : ((value15 == 0) ? i : -1);
                        if (num7 >= 0 && num7 < SSoldier.size())
                        {
                            SSoldier[num7] = num6;
                        }
                    }
                }
                break;
            }
            }
        }
        while (num2 != 0);
        DatabaseEnd = memptr;
        ScratchStart = memptr;
    }

void Bh2Engine::ReadLevel()
    {
        std::vector<LevelCommand> list;
        LoadLevelCommands(LevelFileName(level), list);
        int num = 0;
        int value = 0;
        int num2 = 0;
        int alive = 0;
        daytime = 0;
        damage = 100;
        strength = 0.0f;
        artillery = 0;
        bombers = 0;
        artcount = 0;
        clip = 15;
        framedelay = 150;
        freezegun = 0;
        gunmode = 0;
        gamestatus = 3;
        launcher1 = 0;
        launcher2 = 0;
        tankdir = 0;
        apcdir = 0;
        jetdir = 0;
        bomberdir = 0.0f;
        cobradir = 0;
        heldir = 0;
        c130dir = 0;
        soldierfifo = 358;
        for (int i = 0; i < 650; i++)
        {
            ExtraInfo& obj = Extra[i];
            obj.Mode = 1;
            obj.Delay = 0;
            obj.Weapon = 0;
            obj.Alive = 1;
            obj.Steer = 0.0f;
            obj.Pitch = 0.0f;
            obj.Climb = 0.0f;
            obj.SteerDir = 0.0f;
            obj.PitchDir = 0.0f;
            obj.ClimbDir = 0.0f;
            obj.Velocity = 0.0f;
            obj.Acceleration = 0.0f;
        }
        for (int i = 0; i <= 7; i++)
        {
            Object[i].Visible = 0;
        }
        for (int i = 20; i < 536; i++)
        {
            Object[i].Visible = 0;
        }
        for (int i = 358; i <= 453; i++)
        {
            ObjectInfo& obj2 = Object[i];
            obj2.Visible = 0;
            obj2.Parent = -1;
            obj2.RotateX = 0.0f;
            obj2.RotateY = 0.0f;
            obj2.RotateZ = 0.0f;
            obj2.RotateZInc = 0.0f;
        }
        Object[520].Visible = 1;
        Object[521].Visible = 1;
        Object[522].Visible = 1;
        Object[523].Visible = 1;
        Object[524].Visible = 1;
        Object[525].Visible = 1;
        Object[526].Visible = 1;
        Object[527].Visible = 1;
        Object[528].Visible = 1;
        Object[529].Visible = 1;
        Object[530].Visible = 1;
        Object[531].Visible = 1;
        Object[532].Visible = 1;
        for (int i = 0; i < 4; i++)
        {
            flarecount[i] = 0;
        }
        for (int i = 0; i < 4; i++)
        {
            Flare[i].Visible = 0;
        }
        for (int i = 0; i < 12; i++)
        {
            Fire[i].Visible = 0;
        }
        for (int i = 49; i <= 60; i++)
        {
            ObjectInfo& obj3 = Object[i];
            obj3.Parent = i - 12;
            obj3.RotateX = 0.0f;
            obj3.RotateY = 0.0f;
            obj3.RotateZ = 0.0f;
            obj3.TranslateX = 0.0f;
            obj3.TranslateY = 0.0f;
            obj3.TranslateZ = 0.0f;
            obj3.RotateXInc = 0.0f;
            obj3.RotateYInc = 0.0f;
            obj3.RotateZInc = 0.0f;
            Extra[i].TranslateX = 0.0f;
            Extra[i].TranslateY = 0.0f;
            Extra[i].TranslateZ = 0.0f;
        }
        altgun1 = 0;
        altgun2 = 0;
        cameray = 180.0f;
        for (int i = 0; i < 8; i++)
        {
            DropInfo& obj4 = drop[i];
            obj4.passtoggle = 1;
            obj4.passmask = 1;
            obj4.passnumber = 127;
            obj4.paratoggle = 0;
            obj4.vicinity = 0;
            obj4.troops1 = 0;
            obj4.troops2 = 0;
            obj4.hdrop = 0;
            obj4.adrop = 0;
            obj4.pdrop = 0;
            obj4.mdrop = 0;
            obj4.hcount = 0;
            obj4.acount = 0;
            obj4.pcount = 0;
            obj4.mcount = 0;
        }
        for (const auto& _cmd : list)
        {
            const std::string& text = _cmd.name;
            const std::vector<int>& array = _cmd.args;
            if (text == "Object")
            {
                num = array[0];
                if (num == 210)
                {
                    num2 = 0;
                }
                Object[num].Visible = 1;
                if (num >= 117 && num <= 141)
                {
                    alive = 4;
                }
                if (num >= 142 && num <= 217)
                {
                    alive = 8;
                }
                Extra[num].Alive = alive;
            }
            if (text == "ObjectInc")
            {
                num++;
                num2++;
                Object[num].Visible = 1;
                Extra[num].Alive = alive;
            }
            if (text == "Delay")
            {
                Extra[num].Delay = array[0];
                Object[num].Visible = 0;
            }
            DropInfo& dropInfo = drop[num2 & 7];
            if (text == "passes")
            {
                value = array[0];
                dropInfo.passnumber = (uint8_t)std::clamp(value, 1, 127);
            }
            if (text == "alternate")
            {
                dropInfo.passmask = 0;
            }
            if (text == "far")
            {
                dropInfo.vicinity = 1;
            }
            if (text == "troops1")
            {
                value = array[0];
                dropInfo.troops1 = (uint8_t)std::clamp(value, 0, 16);
            }
            if (text == "troops2")
            {
                value = array[0];
                dropInfo.troops2 = (uint8_t)std::clamp(value, 0, 16);
            }
            if (text == "hdrop")
            {
                value = array[0];
                dropInfo.hdrop = (uint8_t)std::clamp(value, 0, 4);
            }
            if (text == "adrop")
            {
                value = array[0];
                dropInfo.adrop = (uint8_t)std::clamp(value, 0, 4);
            }
            if (text == "pdrop")
            {
                value = array[0];
                dropInfo.pdrop = (uint8_t)std::clamp(value, 0, 4);
            }
            if (text == "mdrop")
            {
                if (array.size() != 0)
                {
                    value = array[0];
                }
                dropInfo.mdrop = (uint8_t)std::clamp(value, 0, 4);
            }
            if (text == "Ammo")
            {
                bullets = std::min(array[0], 500);
                rounds = std::min(array[1], 20);
                missiles = std::min(array[2], 20);
                flares = std::min(array[3], 20);
            }
            if (text == "Bombers")
            {
                bombers = 1;
            }
            if (text == "Aggression")
            {
                aggtank = array[0] + 320;
                aggjet = array[1] + 500;
                agghelgun = array[2] + 40;
                agghelroc = array[3] + 50;
            }
            if (text == "Daytime")
            {
                daytime = 1;
            }
            if (text == "Spotlight" && daytime == 0)
            {
                Object[1].Visible = 1;
            }
            if (text == "Crosshair")
            {
                Object[535].Visible = 1;
            }
            if (text == "AltGun")
            {
                altgun1 = 1;
            }
            if (text == "AltGun2")
            {
                altgun1 = 2;
            }
            int num3 = (text == "West") ? 4 : ((text == "East") ? 3 : ((text == "South") ? 2 : ((text == "North") ? 1 : 0)));
            if (num3 != 0)
            {
                if (num >= 37 && num <= 48)
                {
                    tankdir = num3;
                }
                if (num >= 73 && num <= 84)
                {
                    apcdir = num3;
                }
                if (num >= 117 && num <= 132)
                {
                    jetdir = num3;
                }
                if (num >= 133 && num <= 141)
                {
                    bomberdir = num3;
                }
                if (num >= 142 && num <= 153)
                {
                    cobradir = num3;
                }
                if (num >= 178 && num <= 185)
                {
                    heldir = num3;
                }
                if (num >= 210 && num <= 217)
                {
                    c130dir = num3;
                }
            }
        }
        DayTime();
        if (altgun1 == 0)
        {
            Object[20].Visible = 1;
            Object[21].Visible = 1;
            Object[22].Visible = 1;
        }
        if (altgun1 == 1)
        {
            Object[23].Visible = 1;
        }
        if (altgun1 == 2)
        {
            Object[25].Visible = 1;
        }
        if (bullets == 0)
        {
            gunmode = 2;
            Object[20].Visible = 0;
            Object[21].Visible = 0;
            Object[22].Visible = 0;
            Object[23].Visible = 0;
            Object[24].Visible = 0;
            Object[25].Visible = 0;
            Object[26].Visible = 1;
            Object[27].Visible = 1;
        }
        num2 = 0;
        for (int i = 37; i <= 48; i++)
        {
            if (Object[i].Visible == 1 || Extra[i].Delay > 0)
            {
                strength += 10.0f;
            }
        }
        for (int i = 73; i <= 76; i++)
        {
            if (Object[i].Visible == 1 || Extra[i].Delay > 0)
            {
                strength += 6.0f;
            }
        }
        for (int i = 77; i <= 84; i++)
        {
            if (Object[i].Visible == 1 || Extra[i].Delay > 0)
            {
                strength += 11.0f;
            }
        }
        for (int i = 117; i <= 132; i++)
        {
            if (Object[i].Visible == 1 || Extra[i].Delay > 0)
            {
                strength += 10.0f;
            }
        }
        for (int i = 142; i <= 153; i++)
        {
            if (Object[i].Visible == 1 || Extra[i].Delay > 0)
            {
                strength += 10.0f;
            }
        }
        for (int i = 178; i <= 185; i++)
        {
            if (Object[i].Visible == 1 || Extra[i].Delay > 0)
            {
                strength += 6.0f;
            }
        }
        for (int i = 210; i <= 217; i++)
        {
            if (Object[i].Visible == 1 || Extra[i].Delay > 0)
            {
                strength += (int)drop[num2].troops1;
                strength += (int)drop[num2].troops2;
            }
            num2++;
        }
        percentage = strength;
    }

void Bh2Engine::resetviewmatrix()
    {
        view.m1 = 1.0f;
        view.m2 = 0.0f;
        view.m3 = 0.0f;
        view.m4 = 0.0f;
        view.m5 = 1.0f;
        view.m6 = 0.0f;
        view.m7 = 0.0f;
        view.m8 = 0.0f;
        view.m9 = 1.0f;
        view.tx = 0.0f;
        view.ty = 820.0f;
        view.tz = 0.0f;
    }

void Bh2Engine::setviewmatrix()
    {
        float a = (0.0f - camerax) * (3.14159265f / 180.0f);
        float num = (0.0f - cameray) * (3.14159265f / 180.0f);
        float a2 = (0.0f - cameraz) * (3.14159265f / 180.0f);
        if (fabs(shakey) < 0.1f)
        {
            shakey = 0.0f;
        }
        else
        {
            num += shakey * (3.14159265f / 180.0f);
            shakey *= -0.85f;
        }
        float num2 = cos(a);
        float num3 = sin(a);
        float num4 = cos(num);
        float num5 = sin(num);
        float num6 = cos(a2);
        float num7 = sin(a2);
        view.m1 = num4 * num6 - num3 * num5 * num7;
        view.m2 = num6 * num3 * num5 + num4 * num7;
        view.m3 = (0.0f - num2) * num5;
        view.m4 = (0.0f - num2) * num7;
        view.m5 = num2 * num6;
        view.m6 = num3;
        view.m7 = num6 * num5 + num4 * num3 * num7;
        view.m8 = num5 * num7 - num4 * num6 * num3;
        view.m9 = num2 * num4;
    }

void Bh2Engine::resetobjectmatrix(int objnumber)
    {
        ObjectInfo& obj = Object[objnumber];
        obj.Mat1 = 1.0f;
        obj.Mat2 = 0.0f;
        obj.Mat3 = 0.0f;
        obj.Mat4 = 0.0f;
        obj.Mat5 = 1.0f;
        obj.Mat6 = 0.0f;
        obj.Mat7 = 0.0f;
        obj.Mat8 = 0.0f;
        obj.Mat9 = 1.0f;
    }

void Bh2Engine::concatmatrix(int p, int c)
    {
        ObjectInfo& objectInfo = Object[p];
        ObjectInfo& objectInfo2 = Object[c];
        float mat = objectInfo2.Mat1 * objectInfo.Mat1 + objectInfo2.Mat2 * objectInfo.Mat4 + objectInfo2.Mat3 * objectInfo.Mat7;
        float mat2 = objectInfo2.Mat1 * objectInfo.Mat2 + objectInfo2.Mat2 * objectInfo.Mat5 + objectInfo2.Mat3 * objectInfo.Mat8;
        float mat3 = objectInfo2.Mat1 * objectInfo.Mat3 + objectInfo2.Mat2 * objectInfo.Mat6 + objectInfo2.Mat3 * objectInfo.Mat9;
        float mat4 = objectInfo2.Mat4 * objectInfo.Mat1 + objectInfo2.Mat5 * objectInfo.Mat4 + objectInfo2.Mat6 * objectInfo.Mat7;
        float mat5 = objectInfo2.Mat4 * objectInfo.Mat2 + objectInfo2.Mat5 * objectInfo.Mat5 + objectInfo2.Mat6 * objectInfo.Mat8;
        float mat6 = objectInfo2.Mat4 * objectInfo.Mat3 + objectInfo2.Mat5 * objectInfo.Mat6 + objectInfo2.Mat6 * objectInfo.Mat9;
        float mat7 = objectInfo2.Mat7 * objectInfo.Mat1 + objectInfo2.Mat8 * objectInfo.Mat4 + objectInfo2.Mat9 * objectInfo.Mat7;
        float mat8 = objectInfo2.Mat7 * objectInfo.Mat2 + objectInfo2.Mat8 * objectInfo.Mat5 + objectInfo2.Mat9 * objectInfo.Mat8;
        float mat9 = objectInfo2.Mat7 * objectInfo.Mat3 + objectInfo2.Mat8 * objectInfo.Mat6 + objectInfo2.Mat9 * objectInfo.Mat9;
        float num = objectInfo2.Mat10 * objectInfo.Mat1 + objectInfo2.Mat11 * objectInfo.Mat4 + objectInfo2.Mat12 * objectInfo.Mat7;
        float num2 = objectInfo2.Mat10 * objectInfo.Mat2 + objectInfo2.Mat11 * objectInfo.Mat5 + objectInfo2.Mat12 * objectInfo.Mat8;
        float num3 = objectInfo2.Mat10 * objectInfo.Mat3 + objectInfo2.Mat11 * objectInfo.Mat6 + objectInfo2.Mat12 * objectInfo.Mat9;
        objectInfo2.Mat1 = mat;
        objectInfo2.Mat2 = mat2;
        objectInfo2.Mat3 = mat3;
        objectInfo2.Mat4 = mat4;
        objectInfo2.Mat5 = mat5;
        objectInfo2.Mat6 = mat6;
        objectInfo2.Mat7 = mat7;
        objectInfo2.Mat8 = mat8;
        objectInfo2.Mat9 = mat9;
        objectInfo2.Mat10 = objectInfo.Mat10 + num;
        objectInfo2.Mat11 = objectInfo.Mat11 + num2;
        objectInfo2.Mat12 = objectInfo.Mat12 + num3;
    }

void Bh2Engine::rotatex(int objnum)
    {
        ObjectInfo& objectInfo = Object[objnum];
        float a = objectInfo.RotateX * (3.14159265f / 180.0f);
        float num = cos(a);
        float num2 = sin(a);
        float mat = objectInfo.Mat2 * num - objectInfo.Mat3 * num2;
        float mat2 = objectInfo.Mat3 * num + objectInfo.Mat2 * num2;
        float mat3 = objectInfo.Mat5 * num - objectInfo.Mat6 * num2;
        float mat4 = objectInfo.Mat6 * num + objectInfo.Mat5 * num2;
        float mat5 = objectInfo.Mat8 * num - objectInfo.Mat9 * num2;
        float mat6 = objectInfo.Mat9 * num + objectInfo.Mat8 * num2;
        objectInfo.Mat2 = mat;
        objectInfo.Mat3 = mat2;
        objectInfo.Mat5 = mat3;
        objectInfo.Mat6 = mat4;
        objectInfo.Mat8 = mat5;
        objectInfo.Mat9 = mat6;
    }

void Bh2Engine::rotatey(int objnum)
    {
        ObjectInfo& objectInfo = Object[objnum];
        float a = objectInfo.RotateY * (3.14159265f / 180.0f);
        float num = cos(a);
        float num2 = sin(a);
        float mat = objectInfo.Mat1 * num + objectInfo.Mat3 * num2;
        float mat2 = objectInfo.Mat4 * num + objectInfo.Mat6 * num2;
        float mat3 = objectInfo.Mat7 * num + objectInfo.Mat9 * num2;
        float mat4 = objectInfo.Mat3 * num - objectInfo.Mat1 * num2;
        float mat5 = objectInfo.Mat6 * num - objectInfo.Mat4 * num2;
        float mat6 = objectInfo.Mat9 * num - objectInfo.Mat7 * num2;
        objectInfo.Mat1 = mat;
        objectInfo.Mat4 = mat2;
        objectInfo.Mat7 = mat3;
        objectInfo.Mat3 = mat4;
        objectInfo.Mat6 = mat5;
        objectInfo.Mat9 = mat6;
    }

void Bh2Engine::rotatez(int objnum)
    {
        ObjectInfo& objectInfo = Object[objnum];
        float a = objectInfo.RotateZ * (3.14159265f / 180.0f);
        float num = cos(a);
        float num2 = sin(a);
        float mat = objectInfo.Mat1 * num - objectInfo.Mat2 * num2;
        float mat2 = objectInfo.Mat4 * num - objectInfo.Mat5 * num2;
        float mat3 = objectInfo.Mat7 * num - objectInfo.Mat8 * num2;
        float mat4 = objectInfo.Mat2 * num + objectInfo.Mat1 * num2;
        float mat5 = objectInfo.Mat5 * num + objectInfo.Mat4 * num2;
        float mat6 = objectInfo.Mat8 * num + objectInfo.Mat7 * num2;
        objectInfo.Mat1 = mat;
        objectInfo.Mat4 = mat2;
        objectInfo.Mat7 = mat3;
        objectInfo.Mat2 = mat4;
        objectInfo.Mat5 = mat5;
        objectInfo.Mat8 = mat6;
    }

void Bh2Engine::ConcatenateViewMatrix()
    {
        for (int i = 0; Object[i].Visible != -1; i++)
        {
            ObjectInfo& objectInfo = Object[i];
            if (objectInfo.Visible == 1)
            {
                objectInfo.Mat10 -= view.tx;
                objectInfo.Mat11 -= view.ty;
                objectInfo.Mat12 -= view.tz;
                float mat = objectInfo.Mat1 * view.m1 + objectInfo.Mat2 * view.m4 + objectInfo.Mat3 * view.m7;
                float mat2 = objectInfo.Mat1 * view.m2 + objectInfo.Mat2 * view.m5 + objectInfo.Mat3 * view.m8;
                float mat3 = objectInfo.Mat1 * view.m3 + objectInfo.Mat2 * view.m6 + objectInfo.Mat3 * view.m9;
                float mat4 = objectInfo.Mat4 * view.m1 + objectInfo.Mat5 * view.m4 + objectInfo.Mat6 * view.m7;
                float mat5 = objectInfo.Mat4 * view.m2 + objectInfo.Mat5 * view.m5 + objectInfo.Mat6 * view.m8;
                float mat6 = objectInfo.Mat4 * view.m3 + objectInfo.Mat5 * view.m6 + objectInfo.Mat6 * view.m9;
                float mat7 = objectInfo.Mat7 * view.m1 + objectInfo.Mat8 * view.m4 + objectInfo.Mat9 * view.m7;
                float mat8 = objectInfo.Mat7 * view.m2 + objectInfo.Mat8 * view.m5 + objectInfo.Mat9 * view.m8;
                float mat9 = objectInfo.Mat7 * view.m3 + objectInfo.Mat8 * view.m6 + objectInfo.Mat9 * view.m9;
                float mat10 = objectInfo.Mat10 * view.m1 + objectInfo.Mat11 * view.m4 + objectInfo.Mat12 * view.m7;
                float mat11 = objectInfo.Mat10 * view.m2 + objectInfo.Mat11 * view.m5 + objectInfo.Mat12 * view.m8;
                float mat12 = objectInfo.Mat10 * view.m3 + objectInfo.Mat11 * view.m6 + objectInfo.Mat12 * view.m9;
                objectInfo.Mat1 = mat;
                objectInfo.Mat2 = mat2;
                objectInfo.Mat3 = mat3;
                objectInfo.Mat4 = mat4;
                objectInfo.Mat5 = mat5;
                objectInfo.Mat6 = mat6;
                objectInfo.Mat7 = mat7;
                objectInfo.Mat8 = mat8;
                objectInfo.Mat9 = mat9;
                objectInfo.Mat10 = mat10;
                objectInfo.Mat11 = mat11;
                objectInfo.Mat12 = mat12;
            }
        }
    }

void Bh2Engine::InitPS2()
    {
        SetInvisible(Object[520].DataPtr);
        SetInvisible(Object[521].DataPtr);
        SetInvisible(Object[522].DataPtr);
        SetInvisible(Object[523].DataPtr);
        SetInvisible(Object[524].DataPtr);
        SetInvisible(Object[525].DataPtr);
        SetInvisible(Object[526].DataPtr);
        SetInvisible(Object[527].DataPtr);
        SetInvisible(Object[528].DataPtr);
        SetInvisible(Object[529].DataPtr);
        SetInvisible(Object[530].DataPtr);
        SetInvisible(Object[531].DataPtr);
    }

void Bh2Engine::SetInvisible(int p)
    {
        while (true)
        {
            int i = mem[p].i;
            int num = (i >> 24) & 0xFF;
            if (num == 0)
            {
                break;
            }
            if (num >= 32)
            {
                mem[p].i = i | 0x40000000;
            }
            int num2 = (i >> 8) & 0xFF;
            if (num2 == 0)
            {
                break;
            }
            p += num2;
        }
    }

bool Bh2Engine::IsDynamicObject(int obj)
    {
        if (obj < 250 || obj > 293)
        {
            if (obj >= 520)
            {
                return obj <= 531;
            }
            return false;
        }
        return true;
    }

void Bh2Engine::ApplyTexture(int texnums, int type)
    {
        switch (type)
        {
        case 0:
            rsType = 0;
            rsTexNums = 0;
            rsColorKey = false;
            return;
        case 6:
            return;
        }
        if (texnums != rsTexNums)
        {
            rsTexNums = texnums;
            int num = (texnums >> 16) & 0xFFFF;
            rsSurface = ((num < 240) ? Texture[num].txtrsurf : 0);
        }
        if (type != rsType && type >= 1 && type <= 5)
        {
            rsType = type;
            if (type == 4)
            {
                rsColorKey = true;
            }
        }
    }

int Bh2Engine::BoundTest(const ObjectInfo& o, int p, int sides)
    {
        bool flag = true;
        bool flag2 = false;
        float num = windowsize;
        float num2 = windowsize - 1;
        float num3 = windowheight - 1;
        float num4 = windowsize >> 1;
        float num5 = windowheight >> 1;
        int num6 = -1;
        int num7 = 0;
        while (num7 < sides)
        {
            float f = mem[p].f;
            float f2 = mem[p + 1].f;
            float f3 = mem[p + 2].f;
            float num8 = f * o.Mat1 + f2 * o.Mat4 + f3 * o.Mat7 + o.Mat10;
            float num9 = 0.0f - (f * o.Mat2 + f2 * o.Mat5 + f3 * o.Mat8 + o.Mat11);
            float num10 = 0.0f - (f * o.Mat3 + f2 * o.Mat6 + f3 * o.Mat9 + o.Mat12);
            int num11 = RoundInt(num10);
            if (num11 >= 32700)
            {
                return -1;
            }
            bool flag3 = num11 < 10;
            flag &= flag3;
            flag2 |= flag3;
            if (!flag3)
            {
                float num12 = num / num10;
                float num13 = num8 * num12 + num4;
                float num14 = num9 * num12 + num5;
                int num15 = 0;
                if (num13 < 0.0f)
                {
                    num15 |= 0x1000000;
                }
                if (num13 > num2)
                {
                    num15 |= 0x10000;
                }
                if (num14 < 0.0f)
                {
                    num15 |= 0x100;
                }
                if (num14 > num3)
                {
                    num15 |= 1;
                }
                num6 &= num15;
            }
            num7++;
            p += 3;
        }
        if (flag)
        {
            return -1;
        }
        if (flag2)
        {
            return 0;
        }
        if (num6 == 0)
        {
            return 0;
        }
        return -1;
    }

int Bh2Engine::RoundInt(float v)
    {
        return (int)std::rint(v);
    }

void Bh2Engine::SoundSetup()
    {
        for (int i = 0; i < 68; i++)
        {
            DSndBuf[i] = i;
        }
        Load(0, "AntiAir.wav", 10908, 44, 22050, 0, 9);
        Load(10, "MachineGun.wav", 8332, 44, 22050, 0, 9);
        Load(20, "Tank.wav", 59214, 44, 22050, 0, 0);
        Load(21, "Truck.wav", 164140, 44, 22050, 0, 0);
        Load(22, "Jet.wav", 137832, 44, 22050, 0, 0);
        Load(23, "Bomber.wav", 20934, 45, 22050, 0, 0);
        Load(24, "Cobra.wav", 58112, 44, 22050, 0, 0);
        Load(25, "CH53.wav", 45484, 44, 22050, 0, 0);
        Load(26, "C130.wav", 161372, 44, 22050, 0, 0);
        Load(27, "Prize.wav", 17836, 44, 22050, 0, 0);
        Load(28, "Metalbig.wav", 7564, 44, 22050, 0, 0);
        Load(29, "Metalshort.wav", 4930, 44, 22050, 0, 0);
        Load(30, "Ricocht1.wav", 13708, 44, 11025, 0, 0);
        Load(31, "Ricocht2.wav", 4536, 44, 11025, 0, 0);
        Load(32, "Ricocht3.wav", 8236, 44, 11025, 0, 0);
        Load(33, "Ricocht4.wav", 6316, 44, 11025, 0, 0);
        Load(34, "Pistol.wav", 8140, 44, 22050, 0, 1);
        Load(36, "Rifle.wav", 13932, 44, 22050, 0, 3);
        Load(40, "Missile.wav", 35692, 44, 22050, 0, 1);
        Load(42, "CannonClose.wav", 30124, 44, 22050, 0, 1);
        Load(44, "CannonFar.wav", 31212, 44, 22050, 0, 1);
        Load(46, "ExClose.wav", 42092, 44, 22050, 0, 3);
        Load(50, "ExFar.wav", 39340, 44, 22050, 0, 3);
        Load(54, "ExMuffle.wav", 39340, 44, 22050, 0, 5);
        Load(60, "ExHit.wav", 20212, 44, 22050, 0, 1);
        Load(62, "ExBig.wav", 42668, 44, 22050, 0, 0);
        Load(63, "Soldead1.wav", 16970, 44, 11025, -1500, 0);
        Load(64, "Soldead2.wav", 11360, 44, 11025, -500, 0);
        Load(65, "Soldead3.wav", 10686, 44, 11025, -1500, 0);
        Load(66, "Soldead4.wav", 5912, 44, 11025, -500, 0);
    }

void Bh2Engine::VehicleManager()
    {
        float num = 0.0f;
        float num2 = 0.0f;
        float num3 = 0.0f;
        float num4 = 0.0f;
        float num5 = 0.0f;
        float num6 = 0.0f;
        float num7 = 0.0f;
        float num8 = 0.0f;
        float num9 = 0.0f;
        float num10 = 0.0f;
        float num11 = 0.0f;
        float num12 = 0.0f;
        float num13 = 0.0f;
        float num14 = 0.0f;
        float num15 = 0.0f;
        float num16 = 0.0f;
        float num17 = 0.0f;
        float num18 = 0.0f;
        float num19 = 0.0f;
        float num20 = 0.0f;
        float num21 = 0.0f;
        int num22 = 0;
        float num23 = 0.0f;
        float num24 = 0.0f;
        float num25 = 0.0f;
        float num26 = 0.0f;
        float num27 = 0.0f;
        float num28 = 0.0f;
        float num29 = 0.0f;
        float num30 = 0.0f;
        float num31 = 0.0f;
        int num32 = 0;
        int num33 = 0;
        int num34 = 0;
        int num35 = 0;
        int num36 = 0;
        int num37 = 0;
        int num38 = 0;
        int num39 = 0;
        int num40 = 0;
        int num41 = 0;
        int num42 = 0;
        int num43 = 0;
        for (num34 = 37; num34 <= 48; num34++)
        {
            if (Object[num34].Visible != 1)
            {
                continue;
            }
            switch (Extra[num34].Mode)
            {
            case 1:
                Object[num34 + 12].Visible = 1;
                Object[num34 + 12].RotateY = 0.0f;
                Object[num34 + 24].Visible = 1;
                Object[num34 + 24].RotateX = 0.0f;
                Extra[num34].MaxSpeed = 20.0f;
                Extra[num34].Mode = 2;
                num40 = 1;
                randomnumber = tankdir;
                if (tankdir == 0)
                {
                    randomnumber = (rand() >> 13) + 1;
                }
                do
                {
                    switch (randomnumber)
                    {
                    case 1:
                        num15 = (float)(rand() >> 1) - 8192.0f;
                        num17 = (float)(rand() >> 4) * -1.0f - 7500.0f;
                        Object[num34].RotateY = 180.0f;
                        break;
                    case 2:
                        num15 = (float)(rand() >> 1) - 8192.0f;
                        num17 = (float)(rand() >> 4) + 7500.0f;
                        Object[num34].RotateY = 0.0f;
                        break;
                    case 3:
                        num15 = (float)(rand() >> 4) + 7500.0f;
                        num17 = (float)(rand() >> 1) - 8192.0f;
                        Object[num34].RotateY = 90.0f;
                        break;
                    case 4:
                        num15 = (float)(rand() >> 4) * -1.0f - 7500.0f;
                        num17 = (float)(rand() >> 1) - 8192.0f;
                        Object[num34].RotateY = 270.0f;
                        break;
                    }
                    hmapx = (int)((num15 + 15000.0f) * 0.05f);
                    hmapz = (int)((num17 + 15000.0f) * 0.05f);
                    hdata = M(hmapx + hmapz * 1501);
                    if (hdata < 32)
                    {
                        Object[num34].TranslateX = num15;
                        Object[num34].TranslateZ = num17;
                        num40 = 0;
                    }
                }
                while (num40 != 0);
                break;
            case 2:
                Extra[num34].Acceleration = 0.5f;
                Extra[num34].Mode = 3;
                break;
            case 3:
                randomnumber = rand() >> 6;
                if (randomnumber == 310 || randomnumber == 311)
                {
                    Extra[num34].SteerDir = (float)(rand() >> 11) - 7.5f;
                    Extra[num34].Count = (rand() >> 9) + 30;
                    Extra[num34].Mode = 6;
                }
                if (randomnumber >= 320 && randomnumber <= aggtank)
                {
                    Extra[num34].Acceleration = -0.5f;
                    Extra[num34].Mode = 7;
                }
                if (fabs(Object[num34].TranslateX) > 10000.0f || fabs(Object[num34].TranslateZ) > 10000.0f)
                {
                    Extra[num34].TranslateX = (rand() >> 3) - 2048;
                    Extra[num34].TranslateZ = (rand() >> 3) - 2048;
                    num18 = Extra[num34].TranslateX - Object[num34].TranslateX;
                    num20 = Extra[num34].TranslateZ - Object[num34].TranslateZ;
                    num23 = 1.0f / sqrt(num18 * num18 + num20 * num20);
                    num20 *= num23;
                    num23 = acos(0.0f - num20) * 57.29578f;
                    if (num18 > 0.0f)
                    {
                        num23 *= -1.0f;
                    }
                    num23 -= Object[num34].RotateY;
                    if (num23 > 180.0f)
                    {
                        num23 -= 360.0f;
                    }
                    if (num23 < -180.0f)
                    {
                        num23 += 360.0f;
                    }
                    Extra[num34].SteerDir = 24.0f;
                    if (num23 < 0.0f)
                    {
                        Extra[num34].SteerDir = -24.0f;
                    }
                    Extra[num34].Mode = 4;
                }
                break;
            case 4:
                num18 = Extra[num34].TranslateX - Object[num34].TranslateX;
                num20 = Extra[num34].TranslateZ - Object[num34].TranslateZ;
                num15 = Extra[num34].VectorX;
                num17 = Extra[num34].VectorZ;
                num23 = 1.0f / sqrt(num18 * num18 + num20 * num20);
                num18 *= num23;
                num20 *= num23;
                num23 = 1.0f / sqrt(num15 * num15 + num17 * num17);
                num15 *= num23;
                num17 *= num23;
                num23 = num15 * num18 + num17 * num20;
                if (num23 > 0.99f)
                {
                    Extra[num34].Mode = 5;
                    Extra[num34].SteerDir = 0.0f;
                }
                if (fabs(Object[num34 + 12].RotateY) != 0.0f)
                {
                    num23 = Object[num34 + 12].RotateY;
                    if (num23 > 1.5f)
                    {
                        num23 = 1.5f;
                    }
                    if (num23 < -1.5f)
                    {
                        num23 = -1.5f;
                    }
                    Object[num34 + 12].RotateY -= num23;
                }
                if (fabs(Object[num34 + 24].RotateX) != 0.0f)
                {
                    num23 = Object[num34 + 24].RotateX;
                    if (num23 > 1.0f)
                    {
                        num23 = 0.5f;
                    }
                    if (num23 < -1.0f)
                    {
                        num23 = -0.5f;
                    }
                    Object[num34 + 24].RotateX -= num23;
                }
                break;
            case 5:
                if (fabs(Object[num34].TranslateX) < 10000.0f && fabs(Object[num34].TranslateZ < 10000.0f) != 0.0f)
                {
                    Extra[num34].Mode = 3;
                }
                break;
            case 6:
                if (--Extra[num34].Count == 0)
                {
                    Extra[num34].SteerDir = 0.0f;
                    Extra[num34].Mode = 3;
                }
                break;
            case 7:
                if (Extra[num34].Velocity == 0.0f)
                {
                    Extra[num34].Mode = 8;
                    Extra[num34].TranslateX = 0.0f;
                    Extra[num34].TranslateY = 860.0f;
                    Extra[num34].TranslateZ = 0.0f;
                }
                break;
            case 8:
                num18 = Extra[num34].TranslateX - Object[num34].TranslateX;
                num20 = Extra[num34].TranslateZ - Object[num34].TranslateZ;
                num23 = 1.0f / sqrt(num18 * num18 + num20 * num20);
                num18 *= num23;
                num20 *= num23;
                num23 = acos(0.0f - num20) * 57.29578f;
                if (num18 > 0.0f)
                {
                    num23 *= -1.0f;
                }
                num23 -= Object[num34].RotateY;
                if (num23 > 180.0f)
                {
                    num23 -= 360.0f;
                }
                if (num23 < -180.0f)
                {
                    num23 += 360.0f;
                }
                num23 -= Object[num34 + 12].RotateY;
                if (fabs(num23) > 0.25f)
                {
                    if (num23 > 1.5f)
                    {
                        num23 = 1.5f;
                    }
                    if (num23 < -1.5f)
                    {
                        num23 = -1.5f;
                    }
                    Object[num34 + 12].RotateY += num23;
                }
                else
                {
                    Extra[num34].Count = 0;
                    Extra[num34].Mode = 9;
                }
                break;
            case 9:
                resetobjectmatrix(num34);
                resetobjectmatrix(num34 + 12);
                resetobjectmatrix(num34 + 24);
                rotatez(num34);
                rotatex(num34);
                rotatey(num34);
                Object[num34].Mat10 = Object[num34].TranslateX;
                Object[num34].Mat11 = Object[num34].TranslateY;
                Object[num34].Mat12 = Object[num34].TranslateZ;
                rotatey(num34 + 12);
                Object[num34 + 12].Mat10 = Object[num34 + 12].TranslateX;
                Object[num34 + 12].Mat11 = Object[num34 + 12].TranslateY;
                Object[num34 + 12].Mat12 = Object[num34 + 12].TranslateZ;
                rotatex(num34 + 24);
                Object[num34 + 24].Mat10 = Object[num34 + 24].TranslateX;
                Object[num34 + 24].Mat11 = Object[num34 + 24].TranslateY;
                Object[num34 + 24].Mat12 = Object[num34 + 24].TranslateZ;
                concatmatrix(Object[num34 + 12].Parent, num34 + 12);
                concatmatrix(Object[num34 + 24].Parent, num34 + 24);
                num15 = -1.0f * Object[num34 + 24].Mat7;
                num16 = -1.0f * Object[num34 + 24].Mat8;
                num17 = -1.0f * Object[num34 + 24].Mat9;
                num18 = Extra[num34].TranslateX - Object[num34 + 24].Mat10;
                num19 = Extra[num34].TranslateY - Object[num34 + 24].Mat11;
                num20 = Extra[num34].TranslateZ - Object[num34 + 24].Mat12;
                num23 = 1.0f / sqrt(num18 * num18 + num19 * num19 + num20 * num20);
                num18 *= num23;
                num19 *= num23;
                num20 *= num23;
                num23 = num18 * num15 + num19 * num16 + num20 * num17;
                if (num23 < 0.9996f)
                {
                    num40 = Extra[num34].Count;
                    if (num19 > num16)
                    {
                        Object[num34 + 24].RotateX += 0.5f;
                        Extra[num34].Count++;
                    }
                    else
                    {
                        Object[num34 + 24].RotateX -= 0.5f;
                        Extra[num34].Count--;
                    }
                    if ((num40 > 0 && Extra[num34].Count < num40) || (num40 < 0 && Extra[num34].Count > num40))
                    {
                        Extra[num34].Count = 75;
                        Extra[num34].Mode = 10;
                    }
                }
                else
                {
                    Extra[num34].Count = 75;
                    Extra[num34].Mode = 10;
                }
                break;
            case 10:
                if (--Extra[num34].Count == 15)
                {
                    Extra[num34 + 24].Weapon = 1;
                }
                if (Extra[num34].Count == 0)
                {
                    Extra[num34].Mode = 11;
                }
                break;
            case 11:
                Extra[num34].Acceleration = 0.5f;
                Extra[num34].Mode = 3;
                break;
            }
            Extra[num34].Steer = Extra[num34].Steer * 0.9f + Extra[num34].SteerDir * 0.1f;
            Object[num34].RotateY += Extra[num34].Steer * Extra[num34].Velocity * 0.0035f;
            if (Object[num34].RotateY > 180.0f)
            {
                Object[num34].RotateY -= 360.0f;
            }
            if (Object[num34].RotateY < -180.0f)
            {
                Object[num34].RotateY += 360.0f;
            }
            Extra[num34].Velocity += Extra[num34].Acceleration;
            if (Extra[num34].Velocity > Extra[num34].MaxSpeed)
            {
                Extra[num34].Velocity = Extra[num34].MaxSpeed;
                Extra[num34].Acceleration = 0.0f;
            }
            if (Extra[num34].Velocity < 0.0f)
            {
                Extra[num34].Velocity = 0.0f;
                Extra[num34].Acceleration = 0.0f;
            }
            num23 = Object[num34].RotateY * (3.14159265f / 180.0f);
            Extra[num34].VectorX = 0.0f - sin(num23);
            Extra[num34].VectorZ = 0.0f - cos(num23);
            Object[num34].TranslateX += Extra[num34].VectorX * Extra[num34].Velocity;
            Object[num34].TranslateZ += Extra[num34].VectorZ * Extra[num34].Velocity;
            if (Extra[num34].Mode != 3)
            {
                continue;
            }
            if (fabs(Object[num34 + 12].RotateY) != 0.0f)
            {
                num23 = Object[num34 + 12].RotateY;
                if (num23 > 1.5f)
                {
                    num23 = 1.5f;
                }
                if (num23 < -1.5f)
                {
                    num23 = -1.5f;
                }
                Object[num34 + 12].RotateY -= num23;
            }
            if (fabs(Object[num34 + 24].RotateX) != 0.0f)
            {
                num23 = Object[num34 + 24].RotateX;
                if (num23 > 1.0f)
                {
                    num23 = 0.5f;
                }
                if (num23 < -1.0f)
                {
                    num23 = -0.5f;
                }
                Object[num34 + 24].RotateX -= num23;
            }
        }
        for (num34 = 73; num34 <= 84; num34++)
        {
            if (Object[num34].Visible != 1)
            {
                continue;
            }
            switch (Extra[num34].Mode)
            {
            case 1:
                Object[num34 + 12].Visible = 1;
                Object[num34 + 12].RotateX = 0.0f;
                if (num34 >= 77)
                {
                    Object[num34 + 20].Visible = 1;
                    Object[num34 + 20].RotateY = 0.0f;
                    Object[num34 + 28].Visible = 1;
                    Object[num34 + 28].RotateX = 0.0f;
                    Extra[num34].Ammo = 2;
                }
                if (num34 >= 81)
                {
                    num36 = num34 - 81;
                    Object[num34 + 32].Visible = 1;
                    Object[num34 + 32].RotateYInc = (float)(rand() >> 12) + 4.0f;
                    Object[472 + num36].Parent = 109 + num36;
                    Object[472 + num36].Visible = 1;
                    Object[472 + num36].RotateX = 0.0f;
                    Object[472 + num36].RotateY = 0.0f;
                    Object[472 + num36].RotateZ = 0.0f;
                    Object[472 + num36].TranslateX = -48.0f;
                    Object[472 + num36].TranslateY = 0.0f;
                    Object[472 + num36].TranslateZ = 65.0f;
                    Object[472 + num36 + 4].Parent = 109 + num36;
                    Object[472 + num36 + 4].Visible = 1;
                    Object[472 + num36 + 4].RotateX = 0.0f;
                    Object[472 + num36 + 4].RotateY = 0.0f;
                    Object[472 + num36 + 4].RotateZ = 0.0f;
                    Object[472 + num36 + 4].TranslateX = 48.0f;
                    Object[472 + num36 + 4].TranslateY = 0.0f;
                    Object[472 + num36 + 4].TranslateZ = 65.0f;
                    Extra[472 + num36].Alive = 0;
                    Extra[472 + num36 + 4].Alive = 0;
                }
                Extra[num34].MaxSpeed = 20.0f;
                Extra[num34].Alive = 1;
                Extra[num34].Mode = 2;
                num40 = 1;
                randomnumber = apcdir;
                if (apcdir == 0)
                {
                    randomnumber = (rand() >> 13) + 1;
                }
                do
                {
                    switch (randomnumber)
                    {
                    case 1:
                        num15 = (float)(rand() >> 1) - 8192.0f;
                        num17 = (float)(rand() >> 4) * -1.0f - 7500.0f;
                        Object[num34].RotateY = 180.0f;
                        break;
                    case 2:
                        num15 = (float)(rand() >> 1) - 8192.0f;
                        num17 = (float)(rand() >> 4) + 7500.0f;
                        Object[num34].RotateY = 0.0f;
                        break;
                    case 3:
                        num15 = (float)(rand() >> 4) + 7500.0f;
                        num17 = (float)(rand() >> 1) - 8192.0f;
                        Object[num34].RotateY = 90.0f;
                        break;
                    case 4:
                        num15 = (float)(rand() >> 4) * -1.0f - 7500.0f;
                        num17 = (float)(rand() >> 1) - 8192.0f;
                        Object[num34].RotateY = 270.0f;
                        break;
                    }
                    hmapx = (int)((num15 + 15000.0f) * 0.05f);
                    hmapz = (int)((num17 + 15000.0f) * 0.05f);
                    hdata = M(hmapx + hmapz * 1501);
                    if (hdata < 32)
                    {
                        Object[num34].TranslateX = num15;
                        Object[num34].TranslateZ = num17;
                        num40 = 0;
                    }
                }
                while (num40 != 0);
                break;
            case 2:
                Extra[num34].Count2 = (rand() >> 8) + 400;
                Extra[num34].Acceleration = 0.5f;
                Extra[num34].Mode = 3;
                break;
            case 3:
                randomnumber = rand() >> 6;
                if (randomnumber == 320 || randomnumber == 321)
                {
                    Extra[num34].SteerDir = (float)(rand() >> 11) - 7.5f;
                    Extra[num34].Count = (rand() >> 9) + 30;
                    Extra[num34].Mode = 6;
                }
                if (fabs(Object[num34].TranslateX) > 10000.0f || fabs(Object[num34].TranslateZ) > 10000.0f)
                {
                    Extra[num34].TranslateX = (float)(rand() >> 3) - 2048.0f;
                    Extra[num34].TranslateZ = (float)(rand() >> 3) - 2048.0f;
                    num18 = Extra[num34].TranslateX - Object[num34].TranslateX;
                    num20 = Extra[num34].TranslateZ - Object[num34].TranslateZ;
                    num23 = 1.0f / sqrt(num18 * num18 + num20 * num20);
                    num20 *= num23;
                    num23 = acos(0.0f - num20) * 57.29578f;
                    if (num18 > 0.0f)
                    {
                        num23 *= -1.0f;
                    }
                    num23 -= Object[num34].RotateY;
                    if (num23 > 180.0f)
                    {
                        num23 -= 360.0f;
                    }
                    if (num23 < -180.0f)
                    {
                        num23 += 360.0f;
                    }
                    Extra[num34].SteerDir = 24.0f;
                    if (num23 < 0.0f)
                    {
                        Extra[num34].SteerDir = -24.0f;
                    }
                    Extra[num34].Mode = 4;
                    break;
                }
                if (Extra[num34].Alive == 1)
                {
                    num21 = sqrt(Object[num34].TranslateX * Object[num34].TranslateX + Object[num34].TranslateZ * Object[num34].TranslateZ);
                    if (--Extra[num34].Count2 < 0 || num21 < 2800.0f)
                    {
                        Extra[num34].Mode = 7;
                    }
                    break;
                }
                if (Extra[num34].Mode != 6 && num34 < 81)
                {
                    randomnumber = rand() >> 6;
                    if (randomnumber >= 320 && randomnumber <= aggtank)
                    {
                        Extra[num34].Acceleration = -0.5f;
                        Extra[num34].Mode = 12;
                    }
                }
                if (Extra[num34].Mode != 6 && Extra[num34].Ammo > 0 && num34 >= 81)
                {
                    randomnumber = rand() >> 6;
                    if (randomnumber >= 160 && randomnumber <= 163)
                    {
                        Extra[num34].Acceleration = -0.5f;
                        Extra[num34].Mode = 12;
                    }
                }
                break;
            case 4:
                num18 = Extra[num34].TranslateX - Object[num34].TranslateX;
                num20 = Extra[num34].TranslateZ - Object[num34].TranslateZ;
                num15 = Extra[num34].VectorX;
                num17 = Extra[num34].VectorZ;
                num23 = 1.0f / sqrt(num18 * num18 + num20 * num20);
                num18 *= num23;
                num20 *= num23;
                num23 = 1.0f / sqrt(num15 * num15 + num17 * num17);
                num15 *= num23;
                num17 *= num23;
                num23 = num15 * num18 + num17 * num20;
                if (num23 > 0.99f)
                {
                    Extra[num34].Mode = 5;
                    Extra[num34].SteerDir = 0.0f;
                }
                break;
            case 5:
                if (fabs(Object[num34].TranslateX) < 10000.0f && fabs(Object[num34].TranslateZ < 10000.0f) != 0.0f)
                {
                    Extra[num34].Mode = 3;
                }
                break;
            case 6:
                if (--Extra[num34].Count == 0)
                {
                    Extra[num34].SteerDir = 0.0f;
                    Extra[num34].Mode = 3;
                }
                break;
            case 7:
                if (fabs(Object[num34].TranslateX) > 10000.0f || fabs(Object[num34].TranslateZ) > 10000.0f)
                {
                    Extra[num34].Mode = 3;
                    break;
                }
                Extra[num34].Acceleration = -0.5f;
                Extra[num34].Mode = 8;
                break;
            case 8:
                if (Extra[num34].Velocity == 0.0f)
                {
                    Extra[num34].Mode = 9;
                }
                break;
            case 9:
                Object[num34 + 12].RotateX += 2.0f;
                if (Object[num34 + 12].RotateX == 120.0f)
                {
                    Extra[num34].Count = 90;
                    Extra[num34].Alive = 0;
                    Extra[num34].Mode = 10;
                    num17 = 110.0f;
                    for (num35 = 0; num35 <= 5; num35++)
                    {
                        Object[soldierfifo].Visible = 1;
                        Object[soldierfifo].TranslateY = Object[num34].TranslateY + 40.0f;
                        Object[soldierfifo].TranslateX = Object[num34].TranslateX - Extra[num34].VectorX * num17;
                        Object[soldierfifo].TranslateZ = Object[num34].TranslateZ - Extra[num34].VectorZ * num17;
                        Extra[soldierfifo].VectorX = 0.0f - Extra[num34].VectorX;
                        Extra[soldierfifo].VectorZ = 0.0f - Extra[num34].VectorZ;
                        Extra[soldierfifo].Count = (int)num17 - 130;
                        Extra[soldierfifo].Velocity = 6.0f;
                        Extra[soldierfifo].Mode = 9;
                        num17 -= 60.0f;
                        soldierfifo++;
                    }
                }
                break;
            case 10:
                if (--Extra[num34].Count == 0)
                {
                    if (num34 < 77)
                    {
                        Extra[num34].Mode = 0;
                    }
                    else
                    {
                        Extra[num34].Mode = 11;
                    }
                }
                break;
            case 11:
                Object[num34 + 12].RotateX -= 2.0f;
                if (Object[num34 + 12].RotateX == 0.0f)
                {
                    Extra[num34].Acceleration = 0.5f;
                    Extra[num34].Mode = 3;
                }
                break;
            case 12:
                if (Extra[num34].Velocity == 0.0f)
                {
                    Extra[num34].TranslateX = 0.0f;
                    Extra[num34].TranslateY = 860.0f;
                    Extra[num34].TranslateZ = 0.0f;
                    Extra[num34].Mode = 13;
                    if (num34 >= 81)
                    {
                        Extra[num34].TranslateY = 840.0f;
                    }
                }
                break;
            case 13:
                num18 = Extra[num34].TranslateX - Object[num34].TranslateX;
                num20 = Extra[num34].TranslateZ - Object[num34].TranslateZ;
                num23 = 1.0f / sqrt(num18 * num18 + num20 * num20);
                num18 *= num23;
                num20 *= num23;
                num23 = acos(0.0f - num20) * 57.29578f;
                if (num18 > 0.0f)
                {
                    num23 *= -1.0f;
                }
                num23 -= Object[num34].RotateY;
                if (num23 > 180.0f)
                {
                    num23 -= 360.0f;
                }
                if (num23 < -180.0f)
                {
                    num23 += 360.0f;
                }
                num23 -= Object[num34 + 20].RotateY;
                if (fabs(num23) > 0.25f)
                {
                    if (num23 > 1.5f)
                    {
                        num23 = 1.5f;
                    }
                    if (num23 < -1.5f)
                    {
                        num23 = -1.5f;
                    }
                    Object[num34 + 20].RotateY += num23;
                }
                else
                {
                    Extra[num34].Count = 0;
                    Extra[num34].Mode = 14;
                }
                break;
            case 14:
                resetobjectmatrix(num34);
                resetobjectmatrix(num34 + 20);
                resetobjectmatrix(num34 + 28);
                rotatez(num34);
                rotatex(num34);
                rotatey(num34);
                Object[num34].Mat10 = Object[num34].TranslateX;
                Object[num34].Mat11 = Object[num34].TranslateY;
                Object[num34].Mat12 = Object[num34].TranslateZ;
                rotatey(num34 + 20);
                Object[num34 + 20].Mat10 = Object[num34 + 20].TranslateX;
                Object[num34 + 20].Mat11 = Object[num34 + 20].TranslateY;
                Object[num34 + 20].Mat12 = Object[num34 + 20].TranslateZ;
                rotatex(num34 + 28);
                Object[num34 + 28].Mat10 = Object[num34 + 28].TranslateX;
                Object[num34 + 28].Mat11 = Object[num34 + 28].TranslateY;
                Object[num34 + 28].Mat12 = Object[num34 + 28].TranslateZ;
                concatmatrix(Object[num34 + 20].Parent, num34 + 20);
                concatmatrix(Object[num34 + 28].Parent, num34 + 28);
                num15 = -1.0f * Object[num34 + 28].Mat7;
                num16 = -1.0f * Object[num34 + 28].Mat8;
                num17 = -1.0f * Object[num34 + 28].Mat9;
                num18 = Extra[num34].TranslateX - Object[num34 + 28].Mat10;
                num19 = Extra[num34].TranslateY - Object[num34 + 28].Mat11;
                num20 = Extra[num34].TranslateZ - Object[num34 + 28].Mat12;
                num23 = 1.0f / sqrt(num18 * num18 + num19 * num19 + num20 * num20);
                num18 *= num23;
                num19 *= num23;
                num20 *= num23;
                num23 = num18 * num15 + num19 * num16 + num20 * num17;
                if (num23 < 0.9996f)
                {
                    num40 = Extra[num34].Count;
                    if (num19 > num16)
                    {
                        Object[num34 + 28].RotateX += 0.5f;
                        Extra[num34].Count++;
                    }
                    else
                    {
                        Object[num34 + 28].RotateX -= 0.5f;
                        Extra[num34].Count--;
                    }
                    if ((num40 > 0 && Extra[num34].Count < num40) || (num40 < 0 && Extra[num34].Count > num40))
                    {
                        Extra[num34].Count = 60;
                        Extra[num34].Mode = 15;
                        if (num34 >= 81)
                        {
                            Extra[num34].Mode = 18;
                        }
                    }
                }
                else
                {
                    Extra[num34].Count = 60;
                    Extra[num34].Mode = 15;
                    if (num34 >= 81)
                    {
                        Extra[num34].Mode = 18;
                    }
                }
                break;
            case 15:
                if (--Extra[num34].Count == 20)
                {
                    Extra[num34 + 28].Weapon = 1;
                }
                if (Extra[num34].Count == 18)
                {
                    Extra[num34 + 28].Weapon = 1;
                }
                if (Extra[num34].Count == 16)
                {
                    Extra[num34 + 28].Weapon = 1;
                }
                if (Extra[num34].Count == 14)
                {
                    Extra[num34 + 28].Weapon = 1;
                }
                if (Extra[num34].Count == 0)
                {
                    Extra[num34].Mode = 16;
                }
                break;
            case 16:
                Extra[num34].Acceleration = 0.5f;
                Extra[num34].Mode = 3;
                break;
            case 18:
                if (--Extra[num34].Count == 20)
                {
                    Extra[num34].Ammo--;
                    Extra[num34 + 28].Weapon = 1;
                }
                if (Extra[num34].Count == 0)
                {
                    Extra[num34].Mode = 16;
                }
                break;
            }
            Extra[num34].Steer = Extra[num34].Steer * 0.9f + Extra[num34].SteerDir * 0.1f;
            Object[num34].RotateY += Extra[num34].Steer * Extra[num34].Velocity * 0.0035f;
            if (Object[num34].RotateY > 180.0f)
            {
                Object[num34].RotateY -= 360.0f;
            }
            if (Object[num34].RotateY < -180.0f)
            {
                Object[num34].RotateY += 360.0f;
            }
            Extra[num34].Velocity += Extra[num34].Acceleration;
            if (Extra[num34].Velocity > Extra[num34].MaxSpeed)
            {
                Extra[num34].Velocity = Extra[num34].MaxSpeed;
                Extra[num34].Acceleration = 0.0f;
            }
            if (Extra[num34].Velocity < 0.0f)
            {
                Extra[num34].Velocity = 0.0f;
                Extra[num34].Acceleration = 0.0f;
            }
            num23 = Object[num34].RotateY * (3.14159265f / 180.0f);
            Extra[num34].VectorX = 0.0f - sin(num23);
            Extra[num34].VectorZ = 0.0f - cos(num23);
            Object[num34].TranslateX += Extra[num34].VectorX * Extra[num34].Velocity;
            Object[num34].TranslateZ += Extra[num34].VectorZ * Extra[num34].Velocity;
            if (Extra[num34].Mode != 3 || num34 < 77)
            {
                continue;
            }
            if (fabs(Object[num34 + 20].RotateY) != 0.0f)
            {
                num23 = Object[num34 + 20].RotateY;
                if (num23 > 1.5f)
                {
                    num23 = 1.5f;
                }
                if (num23 < -1.5f)
                {
                    num23 = -1.5f;
                }
                Object[num34 + 20].RotateY -= num23;
            }
            if (fabs(Object[num34 + 28].RotateX) != 0.0f)
            {
                num23 = Object[num34 + 28].RotateX;
                if (num23 > 1.0f)
                {
                    num23 = 0.5f;
                }
                if (num23 < -1.0f)
                {
                    num23 = -0.5f;
                }
                Object[num34 + 28].RotateX -= num23;
            }
        }
        for (num34 = 37; num34 <= 48; num34++)
        {
            if (Object[num34].Visible != 1 || (Extra[num34].Mode != 3 && Extra[num34].Mode != 12))
            {
                continue;
            }
            num6 = 40000.0f;
            for (num36 = 73; num36 <= 84; num36++)
            {
                if (Object[num36].Visible != 1)
                {
                    continue;
                }
                num18 = Object[num36].TranslateX - Object[num34].TranslateX;
                num20 = Object[num36].TranslateZ - Object[num34].TranslateZ;
                if (!(fabs(num18) < 1500.0f) || !(fabs(num20) < 1500.0f))
                {
                    continue;
                }
                num21 = sqrt(num18 * num18 + num20 * num20);
                num23 = 1.0f / num21;
                num18 *= num23;
                num20 *= num23;
                num23 = Extra[num34].VectorX * num18 + Extra[num34].VectorZ * num20;
                if (!(num23 > 0.95f))
                {
                    continue;
                }
                if (Extra[num34].Mode != 12)
                {
                    Extra[num34].SteerDir = 12.0f;
                    if (rand() < 16384)
                    {
                        Extra[num34].SteerDir = -12.0f;
                    }
                    Extra[num34].Mode = 12;
                }
                if (num21 < num6)
                {
                    num6 = num21;
                }
            }
            for (num36 = 37; num36 <= 48; num36++)
            {
                if (Object[num36].Visible != 1 || num36 == num34)
                {
                    continue;
                }
                num18 = Object[num36].TranslateX - Object[num34].TranslateX;
                num20 = Object[num36].TranslateZ - Object[num34].TranslateZ;
                if (!(fabs(num18) < 1500.0f) || !(fabs(num20) < 1500.0f))
                {
                    continue;
                }
                num21 = sqrt(num18 * num18 + num20 * num20);
                num23 = 1.0f / num21;
                num18 *= num23;
                num20 *= num23;
                num23 = Extra[num34].VectorX * num18 + Extra[num34].VectorZ * num20;
                if (!(num23 > 0.95f))
                {
                    continue;
                }
                if (Extra[num34].Mode != 12)
                {
                    Extra[num34].SteerDir = 12.0f;
                    if (rand() < 16384)
                    {
                        Extra[num34].SteerDir = -12.0f;
                    }
                    Extra[num34].Mode = 12;
                }
                if (num21 < num6)
                {
                    num6 = num21;
                }
            }
            num18 = -200.0f - Object[num34].TranslateX;
            num20 = -200.0f - Object[num34].TranslateZ;
            if (fabs(num18) < 1500.0f && fabs(num20) < 1500.0f)
            {
                num21 = sqrt(num18 * num18 + num20 * num20);
                num23 = 1.0f / num21;
                num18 *= num23;
                num20 *= num23;
                num23 = Extra[num34].VectorX * num18 + Extra[num34].VectorZ * num20;
                if (num23 > 0.9f)
                {
                    if (Extra[num34].Mode != 12)
                    {
                        Extra[num34].SteerDir = 12.0f;
                        if (rand() < 16384)
                        {
                            Extra[num34].SteerDir = -12.0f;
                        }
                        Extra[num34].Mode = 12;
                    }
                    if (num21 < num6)
                    {
                        num6 = num21;
                    }
                }
            }
            num18 = -200.0f - Object[num34].TranslateX;
            num20 = 200.0f - Object[num34].TranslateZ;
            if (fabs(num18) < 1500.0f && fabs(num20) < 1500.0f)
            {
                num21 = sqrt(num18 * num18 + num20 * num20);
                num23 = 1.0f / num21;
                num18 *= num23;
                num20 *= num23;
                num23 = Extra[num34].VectorX * num18 + Extra[num34].VectorZ * num20;
                if (num23 > 0.9f)
                {
                    if (Extra[num34].Mode != 12)
                    {
                        Extra[num34].SteerDir = 12.0f;
                        if (rand() < 16384)
                        {
                            Extra[num34].SteerDir = -12.0f;
                        }
                        Extra[num34].Mode = 12;
                    }
                    if (num21 < num6)
                    {
                        num6 = num21;
                    }
                }
            }
            num18 = 200.0f - Object[num34].TranslateX;
            num20 = 200.0f - Object[num34].TranslateZ;
            if (fabs(num18) < 1500.0f && fabs(num20) < 1500.0f)
            {
                num21 = sqrt(num18 * num18 + num20 * num20);
                num23 = 1.0f / num21;
                num18 *= num23;
                num20 *= num23;
                num23 = Extra[num34].VectorX * num18 + Extra[num34].VectorZ * num20;
                if (num23 > 0.9f)
                {
                    if (Extra[num34].Mode != 12)
                    {
                        Extra[num34].SteerDir = 12.0f;
                        if (rand() < 16384)
                        {
                            Extra[num34].SteerDir = -12.0f;
                        }
                        Extra[num34].Mode = 12;
                    }
                    if (num21 < num6)
                    {
                        num6 = num21;
                    }
                }
            }
            num18 = 200.0f - Object[num34].TranslateX;
            num20 = -200.0f - Object[num34].TranslateZ;
            if (fabs(num18) < 1500.0f && fabs(num20) < 1500.0f)
            {
                num21 = sqrt(num18 * num18 + num20 * num20);
                num23 = 1.0f / num21;
                num18 *= num23;
                num20 *= num23;
                num23 = Extra[num34].VectorX * num18 + Extra[num34].VectorZ * num20;
                if (num23 > 0.9f)
                {
                    if (Extra[num34].Mode != 12)
                    {
                        Extra[num34].SteerDir = 12.0f;
                        if (rand() < 16384)
                        {
                            Extra[num34].SteerDir = -12.0f;
                        }
                        Extra[num34].Mode = 12;
                    }
                    if (num21 < num6)
                    {
                        num6 = num21;
                    }
                }
            }
            if (Extra[num34].Mode == 12 && num6 == 40000.0f)
            {
                Extra[num34].SteerDir = 0.0f;
                Extra[num34].Mode = 3;
            }
        }
        for (num34 = 73; num34 <= 84; num34++)
        {
            if (Object[num34].Visible != 1 || (Extra[num34].Mode != 3 && Extra[num34].Mode != 17))
            {
                continue;
            }
            num6 = 40000.0f;
            for (num36 = 37; num36 <= 48; num36++)
            {
                if (Object[num36].Visible != 1)
                {
                    continue;
                }
                num18 = Object[num36].TranslateX - Object[num34].TranslateX;
                num20 = Object[num36].TranslateZ - Object[num34].TranslateZ;
                if (!(fabs(num18) < 1500.0f) || !(fabs(num20) < 1500.0f))
                {
                    continue;
                }
                num21 = sqrt(num18 * num18 + num20 * num20);
                num23 = 1.0f / num21;
                num18 *= num23;
                num20 *= num23;
                num23 = Extra[num34].VectorX * num18 + Extra[num34].VectorZ * num20;
                if (!(num23 > 0.95f))
                {
                    continue;
                }
                if (Extra[num34].Mode != 17)
                {
                    Extra[num34].SteerDir = 12.0f;
                    if (rand() < 16384)
                    {
                        Extra[num34].SteerDir = -12.0f;
                    }
                    Extra[num34].Mode = 17;
                }
                if (num21 < num6)
                {
                    num6 = num21;
                }
            }
            for (num36 = 73; num36 <= 84; num36++)
            {
                if (Object[num36].Visible != 1 || num36 == num34)
                {
                    continue;
                }
                num18 = Object[num36].TranslateX - Object[num34].TranslateX;
                num20 = Object[num36].TranslateZ - Object[num34].TranslateZ;
                if (!(fabs(num18) < 1500.0f) || !(fabs(num20) < 1500.0f))
                {
                    continue;
                }
                num21 = sqrt(num18 * num18 + num20 * num20);
                num23 = 1.0f / num21;
                num18 *= num23;
                num20 *= num23;
                num23 = Extra[num34].VectorX * num18 + Extra[num34].VectorZ * num20;
                if (!(num23 > 0.95f))
                {
                    continue;
                }
                if (Extra[num34].Mode != 17)
                {
                    Extra[num34].SteerDir = 12.0f;
                    if (rand() < 16384)
                    {
                        Extra[num34].SteerDir = -12.0f;
                    }
                    Extra[num34].Mode = 17;
                }
                if (num21 < num6)
                {
                    num6 = num21;
                }
            }
            num18 = -200.0f - Object[num34].TranslateX;
            num20 = -200.0f - Object[num34].TranslateZ;
            if (fabs(num18) < 1500.0f && fabs(num20) < 1500.0f)
            {
                num21 = sqrt(num18 * num18 + num20 * num20);
                num23 = 1.0f / num21;
                num18 *= num23;
                num20 *= num23;
                num23 = Extra[num34].VectorX * num18 + Extra[num34].VectorZ * num20;
                if (num23 > 0.9f)
                {
                    if (Extra[num34].Mode != 17)
                    {
                        Extra[num34].SteerDir = 12.0f;
                        if (rand() < 16384)
                        {
                            Extra[num34].SteerDir = -12.0f;
                        }
                        Extra[num34].Mode = 17;
                    }
                    if (num21 < num6)
                    {
                        num6 = num21;
                    }
                }
            }
            num18 = -200.0f - Object[num34].TranslateX;
            num20 = 200.0f - Object[num34].TranslateZ;
            if (fabs(num18) < 1500.0f && fabs(num20) < 1500.0f)
            {
                num21 = sqrt(num18 * num18 + num20 * num20);
                num23 = 1.0f / num21;
                num18 *= num23;
                num20 *= num23;
                num23 = Extra[num34].VectorX * num18 + Extra[num34].VectorZ * num20;
                if (num23 > 0.9f)
                {
                    if (Extra[num34].Mode != 17)
                    {
                        Extra[num34].SteerDir = 12.0f;
                        if (rand() < 16384)
                        {
                            Extra[num34].SteerDir = -12.0f;
                        }
                        Extra[num34].Mode = 17;
                    }
                    if (num21 < num6)
                    {
                        num6 = num21;
                    }
                }
            }
            num18 = 200.0f - Object[num34].TranslateX;
            num20 = 200.0f - Object[num34].TranslateZ;
            if (fabs(num18) < 1500.0f && fabs(num20) < 1500.0f)
            {
                num21 = sqrt(num18 * num18 + num20 * num20);
                num23 = 1.0f / num21;
                num18 *= num23;
                num20 *= num23;
                num23 = Extra[num34].VectorX * num18 + Extra[num34].VectorZ * num20;
                if (num23 > 0.9f)
                {
                    if (Extra[num34].Mode != 17)
                    {
                        Extra[num34].SteerDir = 12.0f;
                        if (rand() < 16384)
                        {
                            Extra[num34].SteerDir = -12.0f;
                        }
                        Extra[num34].Mode = 17;
                    }
                    if (num21 < num6)
                    {
                        num6 = num21;
                    }
                }
            }
            num18 = 200.0f - Object[num34].TranslateX;
            num20 = -200.0f - Object[num34].TranslateZ;
            if (fabs(num18) < 1500.0f && fabs(num20) < 1500.0f)
            {
                num21 = sqrt(num18 * num18 + num20 * num20);
                num23 = 1.0f / num21;
                num18 *= num23;
                num20 *= num23;
                num23 = Extra[num34].VectorX * num18 + Extra[num34].VectorZ * num20;
                if (num23 > 0.9f)
                {
                    if (Extra[num34].Mode != 17)
                    {
                        Extra[num34].SteerDir = 12.0f;
                        if (rand() < 16384)
                        {
                            Extra[num34].SteerDir = -12.0f;
                        }
                        Extra[num34].Mode = 17;
                    }
                    if (num21 < num6)
                    {
                        num6 = num21;
                    }
                }
            }
            if (Extra[num34].Mode == 17 && num6 == 40000.0f)
            {
                Extra[num34].SteerDir = 0.0f;
                Extra[num34].Mode = 3;
            }
        }
        num35 = 0;
        for (num34 = 210; num34 <= 217; num34++)
        {
            if (Object[num34].Visible == 1)
            {
                switch (Extra[num34].Mode)
                {
                case 0:
                    Object[num34].Visible = 0;
                    Object[num34 + 8].Visible = 0;
                    Object[num34 + 16].Visible = 0;
                    Object[num34 + 24].Visible = 0;
                    Object[num34 + 32].Visible = 0;
                    break;
                case 1:
                    Object[num34 + 8].Visible = 1;
                    Object[num34 + 16].Visible = 1;
                    Object[num34 + 24].Visible = 1;
                    Object[num34 + 32].Visible = 1;
                    Object[num34 + 8].RotateZInc = -34.0f;
                    Object[num34 + 16].RotateZInc = -36.0f;
                    Object[num34 + 24].RotateZInc = 35.0f;
                    Object[num34 + 32].RotateZInc = 33.0f;
                    Object[num34].RotateX = 0.0f;
                    Object[num34].TranslateY = (rand() >> 4) + 4000;
                    Extra[num34].Velocity = 140.0f;
                    Extra[num34].Alive = 8;
                    Extra[num34].Mode = 2;
                    if (c130dir == 0)
                    {
                        Object[num34].RotateY = (float)(rand() >> 7) * 1.40625f;
                    }
                    if (c130dir == 1)
                    {
                        Object[num34].RotateY = 180.0f;
                    }
                    if (c130dir == 2)
                    {
                        Object[num34].RotateY = 0.0f;
                    }
                    if (c130dir == 3)
                    {
                        Object[num34].RotateY = 90.0f;
                    }
                    if (c130dir == 4)
                    {
                        Object[num34].RotateY = 270.0f;
                    }
                    num17 = (float)(rand() >> 1) + 32000.0f;
                    if (drop[num35].vicinity == 0)
                    {
                        num15 = (float)(rand() >> 2) - 4096.0f;
                    }
                    else
                    {
                        num15 = (float)(rand() >> 2) - 4096.0f;
                        num15 = ((!(num15 < 0.0f)) ? (num15 + 4096.0f) : (num15 - 4096.0f));
                    }
                    num23 = Object[num34].RotateY * (3.14159265f / 180.0f);
                    Object[num34].TranslateX = num17 * sin(num23) + num15 * cos(num23);
                    Object[num34].TranslateZ = num17 * cos(num23) - num15 * sin(num23);
                    break;
                case 2:
                    if (drop[num35].vicinity == 0 && fabs(Object[num34].TranslateX) < 5000.0f && fabs(Object[num34].TranslateZ) < 5000.0f)
                    {
                        Extra[num34].Count = 1;
                        Extra[num34].Mode = 3;
                        drop[num35].hcount = drop[num35].hdrop;
                        drop[num35].acount = drop[num35].adrop;
                        drop[num35].pcount = drop[num35].pdrop;
                        drop[num35].mcount = drop[num35].mdrop;
                    }
                    if (drop[num35].vicinity == 1 && fabs(Object[num34].TranslateX) < 9000.0f && fabs(Object[num34].TranslateZ) < 9000.0f)
                    {
                        Extra[num34].Count = 1;
                        Extra[num34].Mode = 3;
                        drop[num35].hcount = drop[num35].hdrop;
                        drop[num35].acount = drop[num35].adrop;
                        drop[num35].pcount = drop[num35].pdrop;
                        drop[num35].mcount = drop[num35].mdrop;
                    }
                    break;
                case 3:
                    num21 = sqrt(Object[num34].TranslateX * Object[num34].TranslateX + Object[num34].TranslateZ * Object[num34].TranslateZ);
                    if (--Extra[num34].Count > 0 || !(num21 > 800.0f))
                    {
                        break;
                    }
                    drop[num35].paratoggle ^= 1;
                    randomnumber = rand() >> 12;
                    if (randomnumber >= 4)
                    {
                        randomnumber = 4;
                    }
                    switch (randomnumber)
                    {
                    case 0:
                        if (drop[num35].hcount == 0)
                        {
                            randomnumber = 5;
                        }
                        break;
                    case 1:
                        if (drop[num35].acount == 0)
                        {
                            randomnumber = 5;
                        }
                        break;
                    case 2:
                        if (drop[num35].pcount == 0)
                        {
                            randomnumber = 5;
                        }
                        break;
                    case 3:
                        if (drop[num35].mcount == 0)
                        {
                            randomnumber = 5;
                        }
                        break;
                    case 4:
                        if (drop[num35].troops1 == 0)
                        {
                            randomnumber = 5;
                        }
                        break;
                    }
                    if (randomnumber == 5)
                    {
                        if (drop[num35].troops1 > 0)
                        {
                            randomnumber = 4;
                        }
                        else if (drop[num35].hcount > 0)
                        {
                            randomnumber = 0;
                        }
                        else if (drop[num35].acount > 0)
                        {
                            randomnumber = 1;
                        }
                        else if (drop[num35].pcount > 0)
                        {
                            randomnumber = 2;
                        }
                        else if (drop[num35].mcount > 0)
                        {
                            randomnumber = 3;
                        }
                        else if (randomnumber == 5)
                        {
                            Extra[num34].Mode = 4;
                            drop[num35].troops1 = drop[num35].troops2;
                            drop[num35].troops2 = 0;
                            break;
                        }
                    }
                    Object[294 + parafifo].Visible = 1;
                    Object[294 + parafifo].TranslateX = Object[num34].TranslateX;
                    Object[294 + parafifo].TranslateY = Object[num34].TranslateY;
                    Object[294 + parafifo].TranslateZ = Object[num34].TranslateZ;
                    Object[294 + parafifo].RotateY = Object[num34].RotateY;
                    Object[294 + parafifo].RotateX = 45.0f;
                    Extra[294 + parafifo].Gravity = 0.0f;
                    switch (randomnumber)
                    {
                    case 0:
                        Object[294 + parafifo].Child = 454 + hboxfifo;
                        Object[454 + hboxfifo].Visible = 1;
                        Object[454 + hboxfifo].Parent = 294 + parafifo;
                        Object[454 + hboxfifo].TranslateX = 0.0f;
                        Object[454 + hboxfifo].TranslateY = -250.0f;
                        Object[454 + hboxfifo].TranslateZ = 0.0f;
                        Extra[454 + hboxfifo].Mode = 0;
                        if (++hboxfifo > 3)
                        {
                            hboxfifo = 0;
                        }
                        drop[num35].hcount--;
                        break;
                    case 1:
                        Object[294 + parafifo].Child = 458 + aboxfifo;
                        Object[458 + aboxfifo].Visible = 1;
                        Object[458 + aboxfifo].Parent = 294 + parafifo;
                        Object[458 + aboxfifo].TranslateX = 0.0f;
                        Object[458 + aboxfifo].TranslateY = -250.0f;
                        Object[458 + aboxfifo].TranslateZ = 0.0f;
                        Extra[458 + aboxfifo].Mode = 0;
                        if (++aboxfifo > 3)
                        {
                            aboxfifo = 0;
                        }
                        drop[num35].acount--;
                        break;
                    case 2:
                        Object[294 + parafifo].Child = 462 + pboxfifo;
                        Object[462 + pboxfifo].Visible = 1;
                        Object[462 + pboxfifo].Parent = 294 + parafifo;
                        Object[462 + pboxfifo].TranslateX = 0.0f;
                        Object[462 + pboxfifo].TranslateY = -250.0f;
                        Object[462 + pboxfifo].TranslateZ = 0.0f;
                        Extra[462 + pboxfifo].Mode = 0;
                        if (++pboxfifo > 3)
                        {
                            pboxfifo = 0;
                        }
                        drop[num35].pcount--;
                        break;
                    case 3:
                        Object[294 + parafifo].Child = 466 + mboxfifo;
                        Object[466 + mboxfifo].Visible = 1;
                        Object[466 + mboxfifo].Parent = 294 + parafifo;
                        Object[466 + mboxfifo].TranslateX = 0.0f;
                        Object[466 + mboxfifo].TranslateY = -250.0f;
                        Object[466 + mboxfifo].TranslateZ = 0.0f;
                        Extra[466 + mboxfifo].Mode = 0;
                        if (++mboxfifo > 3)
                        {
                            mboxfifo = 0;
                        }
                        drop[num35].mcount--;
                        break;
                    case 4:
                        Object[294 + parafifo].Child = soldierfifo;
                        Object[soldierfifo].Visible = 1;
                        Object[soldierfifo].Parent = 294 + parafifo;
                        Object[soldierfifo].TranslateX = 0.0f;
                        Object[soldierfifo].TranslateY = -300.0f;
                        Object[soldierfifo].TranslateZ = 0.0f;
                        Extra[soldierfifo].Mode = 1;
                        soldierfifo++;
                        drop[num35].troops1--;
                        break;
                    }
                    if (++parafifo > 63)
                    {
                        parafifo = 0;
                    }
                    Extra[num34].Count = 8;
                    break;
                case 4:
                    if (fabs(Object[num34].TranslateX) > 48000.0f || fabs(Object[num34].TranslateZ) > 48000.0f)
                    {
                        if (--drop[num35].passnumber > 0)
                        {
                            Object[num34].RotateY += 180.0f;
                            Extra[num34].Mode = 2;
                        }
                        else
                        {
                            Extra[num34].Mode = 0;
                        }
                    }
                    break;
                case 5:
                    Extra[num34].PitchDir = -0.5f;
                    Extra[num34].Mode = 6;
                    break;
                case 6:
                    if (framecount2 == 0)
                    {
                        SmokeB[trailbfifo].Visible = 1;
                        SmokeB[trailbfifo].TranslateX = Object[num34].TranslateX + (float)((rand() >> 8) - 64);
                        SmokeB[trailbfifo].TranslateY = Object[num34].TranslateY + (float)((rand() >> 9) - 32);
                        SmokeB[trailbfifo].TranslateZ = Object[num34].TranslateZ + (float)((rand() >> 8) - 64);
                        SmokeB[trailbfifo].ScaleX = 0.4f;
                        SmokeB[trailbfifo].ScaleY = 0.4f;
                        SmokeB[trailbfifo].Shade = 1.0f;
                        if (++trailbfifo > 119)
                        {
                            trailbfifo = 0;
                        }
                        smokecountb[trailbfifo] = 0;
                    }
                    if (Object[num34].RotateX < -20.0f)
                    {
                        Extra[num34].PitchDir = 0.0f;
                    }
                    num23 = 0.0f;
                    if (fabs(Object[num34].TranslateX) < 15000.0f && fabs(Object[num34].TranslateZ) < 15000.0f)
                    {
                        hmapx = (int)((Object[num34].TranslateX + 15000.0f) * 0.05f);
                        hmapz = (int)((Object[num34].TranslateZ + 15000.0f) * 0.05f);
                        hdata = H(hmapx + hmapz * 1501);
                        num23 = hdata * 8;
                    }
                    if (Object[num34].TranslateY < num23 + 100.0f)
                    {
                        Object[num34].Visible = 0;
                        Object[num34 + 8].Visible = 0;
                        Object[num34 + 16].Visible = 0;
                        Object[num34 + 24].Visible = 0;
                        Object[num34 + 32].Visible = 0;
                        ExplodeObjectGround(num34, 40, Object[num34].TranslateX, Object[num34].TranslateY, Object[num34].TranslateZ);
                        craash = num34;
                        num43 = num34 - 210;
                        num41 = drop[num43].troops1 + drop[num43].troops2;
                        percentage -= num41;
                        if (sound == 1)
                        {
                            num15 = fabs(Object[num34].TranslateZ);
                            num17 = fabs(Object[num34].TranslateZ);
                            num41 = ((!(num15 > num17)) ? ((int)(num17 * -0.15f)) : ((int)(num15 * -0.15f)));
                            IDirectSoundBuffer_SetVolume(DSndBuf[62], num41);
                            IDirectSoundBuffer_Play(DSndBuf[62], 0, 0, 0);
                        }
                    }
                    break;
                }
                resetobjectmatrix(num34);
                Extra[num34].Steer = Extra[num34].Steer * 0.92f + Extra[num34].SteerDir * 0.08f;
                Extra[num34].Pitch = Extra[num34].Pitch * 0.92f + Extra[num34].PitchDir * 0.08f;
                Object[num34].RotateX += Extra[num34].Pitch;
                Object[num34].RotateY += Extra[num34].Steer;
                if (Object[num34].RotateY > 180.0f)
                {
                    Object[num34].RotateY -= 360.0f;
                }
                if (Object[num34].RotateY < -180.0f)
                {
                    Object[num34].RotateY += 360.0f;
                }
                rotatez(num34);
                rotatex(num34);
                rotatey(num34);
                Extra[num34].VectorX = Object[num34].Mat7 * -1.0f;
                Extra[num34].VectorY = Object[num34].Mat8 * -1.0f;
                Extra[num34].VectorZ = Object[num34].Mat9 * -1.0f;
                Object[num34].TranslateX += Extra[num34].VectorX * Extra[num34].Velocity;
                Object[num34].TranslateY += Extra[num34].VectorY * Extra[num34].Velocity;
                Object[num34].TranslateZ += Extra[num34].VectorZ * Extra[num34].Velocity;
            }
            num35++;
        }
        for (num34 = 117; num34 <= 132; num34++)
        {
            if (Object[num34].Visible != 1)
            {
                continue;
            }
            switch (Extra[num34].Mode)
            {
            case 0:
                Object[num34].Visible = 0;
                break;
            case 1:
                Object[num34].TranslateY = (float)(rand() >> 3) + 2000.0f;
                Object[num34].RotateX = 0.0f;
                Object[num34].RotateY = 0.0f;
                Object[num34].RotateZ = 0.0f;
                Extra[num34].Velocity = (float)(rand() >> 10) + 160.0f;
                Extra[num34].Alive = 4;
                num15 = (float)(rand() >> 1) - 8192.0f;
                num17 = (float)(rand() >> 1) + 32000.0f;
                randomnumber = jetdir;
                if (jetdir == 0)
                {
                    randomnumber = (rand() >> 13) + 1;
                }
                switch (randomnumber)
                {
                case 1:
                    num23 = 180.0f;
                    break;
                case 2:
                    num23 = 0.0f;
                    break;
                case 3:
                    num23 = 90.0f;
                    break;
                case 4:
                    num23 = 270.0f;
                    break;
                }
                Object[num34].RotateY = num23;
                num23 *= 3.14159265f / 180.0f;
                Object[num34].TranslateX = num17 * sin(num23) + num15 * cos(num23);
                Object[num34].TranslateZ = num17 * cos(num23) - num15 * sin(num23);
                Extra[num34].Mode = 2;
                break;
            case 2:
                randomnumber = rand() >> 6;
                if (randomnumber == 100 && fabs(Object[num34].TranslateX) < 20000.0f && fabs(Object[num34].TranslateZ) < 20000.0f)
                {
                    Extra[num34].SteerDir = ((float)(rand() >> 12) - 3.5f) * 0.75f;
                    Extra[num34].Count = (rand() >> 9) + 30;
                    Extra[num34].Mode = 5;
                }
                if (randomnumber == 300 && fabs(Object[num34].TranslateX) < 20000.0f && fabs(Object[num34].TranslateZ) < 20000.0f)
                {
                    Extra[num34].SteerDir = (float)(rand() >> 13) - 1.5f;
                    Extra[num34].Count = (rand() >> 9) + 30;
                    Extra[num34].Mode = 7;
                    if (Object[num34].TranslateY > 6000.0f)
                    {
                        Extra[num34].PitchDir = -1.0f;
                    }
                    if (Object[num34].TranslateY < 4000.0f)
                    {
                        Extra[num34].PitchDir = 1.0f;
                    }
                }
                if (randomnumber == 400)
                {
                    Extra[num34].TranslateY = (float)(rand() >> 4) + 2000.0f;
                    if (Extra[num34].TranslateY > Object[num34].TranslateY)
                    {
                        Extra[num34].PitchDir = 1.0f;
                    }
                    else
                    {
                        Extra[num34].PitchDir = -1.0f;
                    }
                    Extra[num34].Mode = 8;
                }
                if (randomnumber >= 500 && randomnumber <= aggjet && (fabs(Object[num34].TranslateX) > 16000.0f || fabs(Object[num34].TranslateZ) > 16000.0f))
                {
                    Extra[num34].TranslateX = 0.0f;
                    Extra[num34].TranslateY = 800.0f;
                    Extra[num34].TranslateZ = 0.0f;
                    num18 = Extra[num34].TranslateX - Object[num34].TranslateX;
                    num20 = Extra[num34].TranslateZ - Object[num34].TranslateZ;
                    num23 = 1.0f / sqrt(num18 * num18 + num20 * num20);
                    num20 *= num23;
                    num23 = acos(0.0f - num20) * 57.29578f;
                    if (num18 > 0.0f)
                    {
                        num23 *= -1.0f;
                    }
                    num23 -= Object[num34].RotateY;
                    if (num23 > 180.0f)
                    {
                        num23 -= 360.0f;
                    }
                    if (num23 < -180.0f)
                    {
                        num23 += 360.0f;
                    }
                    Extra[num34].SteerDir = 2.0f;
                    if (num23 < 0.0f)
                    {
                        Extra[num34].SteerDir = -2.0f;
                    }
                    Extra[num34].Count = 180;
                    Extra[num34].Mode = 9;
                }
                break;
            case 3:
                num18 = Extra[num34].TranslateX - Object[num34].TranslateX;
                num20 = Extra[num34].TranslateZ - Object[num34].TranslateZ;
                num15 = Extra[num34].VectorX;
                num17 = Extra[num34].VectorZ;
                num23 = 1.0f / sqrt(num18 * num18 + num20 * num20);
                num18 *= num23;
                num20 *= num23;
                num23 = 1.0f / sqrt(num15 * num15 + num17 * num17);
                num15 *= num23;
                num17 *= num23;
                num23 = num15 * num18 + num17 * num20;
                if (num23 > 0.99f)
                {
                    Extra[num34].Mode = 4;
                    Extra[num34].SteerDir = 0.0f;
                }
                break;
            case 4:
                if (fabs(Object[num34].TranslateX) < 25000.0f && fabs(Object[num34].TranslateZ) < 25000.0f)
                {
                    Extra[num34].Mode = 2;
                }
                break;
            case 5:
                Extra[num34].Count--;
                if (Extra[num34].Count == 0)
                {
                    Extra[num34].Mode = 6;
                    Extra[num34].SteerDir = 0.0f;
                }
                break;
            case 6:
                if (fabs(Object[num34].RotateX) < 0.5f)
                {
                    Object[num34].RotateX = 0.0f;
                    Extra[num34].Mode = 2;
                }
                if (fabs(Object[num34].RotateX) < 5.0f)
                {
                    Object[num34].RotateX *= 0.75f;
                    Extra[num34].Pitch = 0.0f;
                    Extra[num34].PitchDir = 0.0f;
                }
                break;
            case 7:
                if (fabs(Object[num34].RotateX) > 20.0f)
                {
                    Extra[num34].Pitch = 0.0f;
                    Extra[num34].PitchDir = 0.0f;
                }
                if (Object[num34].TranslateY < 2500.0f)
                {
                    Extra[num34].Count = 1;
                }
                Extra[num34].Count--;
                if (Extra[num34].Count <= 0)
                {
                    Extra[num34].Mode = 6;
                    Extra[num34].SteerDir = 0.0f;
                    if (Object[num34].RotateX > 1.0f)
                    {
                        Extra[num34].PitchDir = -1.0f;
                    }
                    if (Object[num34].RotateX < -1.0f)
                    {
                        Extra[num34].PitchDir = 1.0f;
                    }
                }
                break;
            case 8:
                if (fabs(Object[num34].RotateX) > 10.0f)
                {
                    Extra[num34].Pitch = 0.0f;
                    Extra[num34].PitchDir = 0.0f;
                }
                if (Object[num34].RotateX <= 0.0f && Object[num34].TranslateY <= Extra[num34].TranslateY)
                {
                    Extra[num34].PitchDir = 1.0f;
                    Extra[num34].Mode = 6;
                }
                if (Object[num34].RotateX > 0.0f && Object[num34].TranslateY >= Extra[num34].TranslateY)
                {
                    Extra[num34].PitchDir = -1.0f;
                    Extra[num34].Mode = 6;
                }
                break;
            case 9:
                Extra[num34].Count--;
                if (Extra[num34].Count == 0)
                {
                    Extra[num34].SteerDir = 0.0f;
                    Extra[num34].Mode = 2;
                    break;
                }
                num18 = Extra[num34].TranslateX - Object[num34].TranslateX;
                num20 = Extra[num34].TranslateZ - Object[num34].TranslateZ;
                num23 = 1.0f / sqrt(num18 * num18 + num20 * num20);
                num18 *= num23;
                num20 *= num23;
                num23 = acos(0.0f - num20) * 57.29578f;
                if (num18 > 0.0f)
                {
                    num23 *= -1.0f;
                }
                num23 -= Object[num34].RotateY;
                if (num23 > 180.0f)
                {
                    num23 -= 360.0f;
                }
                if (num23 < -180.0f)
                {
                    num23 += 360.0f;
                }
                if (fabs(num23) < 0.5f)
                {
                    Extra[num34].SteerDir = 0.0f;
                    Extra[num34].Steer = 0.0f;
                    if (rand() < 8192 && Extra[num34].Ammo != 0)
                    {
                        Extra[num34].Mode = 10;
                        Extra[num34].Count = 8;
                    }
                    else
                    {
                        Extra[num34].Mode = 12;
                    }
                    num20 = 0.0f - num20;
                    Object[num34].RotateY = acos(num20) * 57.29578f;
                    if (num18 > 0.0f)
                    {
                        Object[num34].RotateY = 0.0f - Object[num34].RotateY;
                    }
                    if (Object[num34].RotateY > 180.0f)
                    {
                        Object[num34].RotateY -= 360.0f;
                    }
                    if (Object[num34].RotateY < -180.0f)
                    {
                        Object[num34].RotateY += 360.0f;
                    }
                }
                else if (fabs(num23) < 32.0f)
                {
                    Extra[num34].Steer = num23 * 0.0625f;
                }
                break;
            case 10:
                num15 = Extra[num34].TranslateX - Object[num34].TranslateX;
                num17 = Extra[num34].TranslateZ - Object[num34].TranslateZ;
                num23 = sqrt(num15 * num15 + num17 * num17);
                if (num23 < 12000.0f)
                {
                    Extra[num34].Mode = 11;
                }
                break;
            case 11:
                if ((Extra[num34].Count & 3) == 0)
                {
                    Extra[num34].Weapon = 2;
                    Extra[num34].Ammo--;
                }
                Extra[num34].Count--;
                if (Extra[num34].Count == 0)
                {
                    Extra[num34].Mode = 2;
                }
                break;
            case 12:
                num18 = Extra[num34].TranslateX - Object[num34].TranslateX;
                num19 = Extra[num34].TranslateY - Object[num34].TranslateY;
                num20 = Extra[num34].TranslateZ - Object[num34].TranslateZ;
                num23 = sqrt(num18 * num18 + num19 * num19 + num20 * num20);
                num19 = asin(num19 / num23);
                if (num19 > 0.0f)
                {
                    num19 = 0.0f - num19;
                }
                Extra[num34].PitchDir = num19 - 0.05f;
                num19 *= 57.29578f;
                if (fabs(Object[num34].RotateX - num19) < 0.5f)
                {
                    Extra[num34].Pitch = 0.0f;
                    Extra[num34].PitchDir = 0.0f;
                    Extra[num34].Mode = 13;
                }
                if (num23 < 6000.0f || Object[num34].TranslateY < 1800.0f)
                {
                    Extra[num34].PitchDir = 1.5f;
                    Extra[num34].Mode = 14;
                }
                break;
            case 13:
                if ((Extra[num34].Count & 1) == 0)
                {
                    Extra[num34].Weapon = 1;
                }
                Extra[num34].Count--;
                if (Extra[num34].Count <= 0)
                {
                    Extra[num34].PitchDir = 1.0f;
                    Extra[num34].Mode = 14;
                }
                if (Object[num34].TranslateY < 1800.0f)
                {
                    Extra[num34].PitchDir = 1.5f;
                    Extra[num34].Mode = 14;
                }
                if (Object[num34].RotateX < -25.0f && Object[num34].TranslateY < 5000.0f)
                {
                    Extra[num34].PitchDir = 1.5f;
                    Extra[num34].Mode = 14;
                }
                break;
            case 14:
                if (Object[num34].RotateX > 15.0f)
                {
                    Extra[num34].PitchDir = 0.0f;
                }
                if (Object[num34].TranslateY > 2200.0f)
                {
                    Extra[num34].PitchDir = 0.0f;
                    Extra[num34].Mode = 7;
                }
                break;
            case 15:
                Extra[num34].SteerDir = (float)(rand() >> 13) - 1.5f;
                Extra[num34].PitchDir = 0.0f - (float)((rand() >> 14) + 1);
                Object[num34].RotateZInc = (float)(rand() >> 11) - 7.5f;
                Extra[num34].Mode = 16;
                break;
            case 16:
                if (framecount2 == 0)
                {
                    SmokeB[trailbfifo].Visible = 1;
                    SmokeB[trailbfifo].TranslateX = Object[num34].TranslateX + (float)((rand() >> 8) - 64);
                    SmokeB[trailbfifo].TranslateY = Object[num34].TranslateY + (float)((rand() >> 9) - 32);
                    SmokeB[trailbfifo].TranslateZ = Object[num34].TranslateZ + (float)((rand() >> 8) - 64);
                    SmokeB[trailbfifo].ScaleX = 0.6f;
                    SmokeB[trailbfifo].ScaleY = 0.6f;
                    SmokeB[trailbfifo].Shade = 1.0f;
                    if (++trailbfifo > 119)
                    {
                        trailbfifo = 0;
                    }
                    smokecountb[trailbfifo] = 0;
                }
                if (Object[num34].RotateX < -20.0f)
                {
                    Extra[num34].PitchDir = 0.0f;
                }
                num23 = 0.0f;
                if (fabs(Object[num34].TranslateX) < 15000.0f && fabs(Object[num34].TranslateZ) < 15000.0f)
                {
                    hmapx = (int)((Object[num34].TranslateX + 15000.0f) * 0.05f);
                    hmapz = (int)((Object[num34].TranslateZ + 15000.0f) * 0.05f);
                    hdata = H(hmapx + hmapz * 1501);
                    num23 = hdata * 8;
                }
                if (Object[num34].TranslateY < num23 + 100.0f)
                {
                    Object[num34].Visible = 0;
                    if (fabs(Object[num34].TranslateX) < 300.0f && fabs(Object[num34].TranslateZ) < 300.0f)
                    {
                        shakey = 2.0f;
                        damage -= 5;
                    }
                    ExplodeObjectGround(num34, 40, Object[num34].TranslateX, Object[num34].TranslateY, Object[num34].TranslateZ);
                    craash = num34;
                    percentage -= 10.0f;
                    if (sound == 1)
                    {
                        num15 = fabs(Object[num34].TranslateZ);
                        num17 = fabs(Object[num34].TranslateZ);
                        num41 = ((!(num15 > num17)) ? ((int)(num17 * -0.15f)) : ((int)(num15 * -0.15f)));
                        IDirectSoundBuffer_SetVolume(DSndBuf[62], num41);
                        IDirectSoundBuffer_Play(DSndBuf[62], 0, 0, 0);
                    }
                }
                break;
            }
            resetobjectmatrix(num34);
            Extra[num34].Steer = Extra[num34].Steer * 0.92f + Extra[num34].SteerDir * 0.08f;
            Extra[num34].Pitch = Extra[num34].Pitch * 0.92f + Extra[num34].PitchDir * 0.08f;
            Object[num34].RotateZ = Extra[num34].Steer * 30.0f;
            Object[num34].RotateX += Extra[num34].Pitch;
            Object[num34].RotateY += Extra[num34].Steer;
            if (Object[num34].RotateY > 180.0f)
            {
                Object[num34].RotateY -= 360.0f;
            }
            if (Object[num34].RotateY < -180.0f)
            {
                Object[num34].RotateY += 360.0f;
            }
            rotatez(num34);
            rotatex(num34);
            rotatey(num34);
            Extra[num34].VectorX = Object[num34].Mat7 * -1.0f;
            Extra[num34].VectorY = Object[num34].Mat8 * -1.0f;
            Extra[num34].VectorZ = Object[num34].Mat9 * -1.0f;
            Object[num34].TranslateX += Extra[num34].VectorX * Extra[num34].Velocity;
            Object[num34].TranslateY += Extra[num34].VectorY * Extra[num34].Velocity;
            Object[num34].TranslateZ += Extra[num34].VectorZ * Extra[num34].Velocity;
            if (Extra[num34].Mode == 2 && (fabs(Object[num34].TranslateX) > 25000.0f || fabs(Object[num34].TranslateZ) > 25000.0f))
            {
                Extra[num34].Mode = 3;
                randomnumber = rand();
                if (randomnumber > 16384)
                {
                    Extra[num34].SteerDir = 2.0f;
                }
                else
                {
                    Extra[num34].SteerDir = -2.0f;
                }
                Extra[num34].PitchDir = 0.0f;
                Extra[num34].TranslateX = (float)(rand() >> 2) - 4096.0f;
                Extra[num34].TranslateZ = (float)(rand() >> 2) - 4096.0f;
            }
            if (Object[num34].TranslateY < 2240.0f && Extra[num34].Mode < 12)
            {
                num15 = Object[num34].TranslateX + Extra[num34].VectorX * 4000.0f;
                num17 = Object[num34].TranslateZ + Extra[num34].VectorZ * 4000.0f;
                if (fabs(num15) < 15000.0f && fabs(num17) < 15000.0f)
                {
                    hmapx = (int)((num15 + 15000.0f) * 0.05f);
                    hmapz = (int)((num17 + 15000.0f) * 0.05f);
                    hdata = H(hmapx + hmapz * 1501);
                    num23 = hdata * 8;
                }
                else
                {
                    num23 = 800.0f;
                }
                if (Object[num34].TranslateY < num23 + 200.0f)
                {
                    Extra[num34].Mode = 14;
                    Extra[num34].PitchDir = 1.0f;
                    Extra[num34].SteerDir = 0.0f;
                }
            }
        }
        for (num34 = 133; num34 <= 141; num34++)
        {
            if (Object[num34].Visible != 1)
            {
                continue;
            }
            switch (Extra[num34].Mode)
            {
            case 0:
                Object[num34].Visible = 0;
                break;
            case 1:
                Object[num34].TranslateY = (float)(rand() >> 4) + 2240.0f;
                Object[num34].RotateX = 0.0f;
                Object[num34].RotateZ = 0.0f;
                Object[num34].RotateY = 0.0f;
                Extra[num34].Velocity = 200.0f;
                Extra[num34].Alive = 4;
                num15 = (float)(rand() >> 2) - 4096.0f;
                num17 = (float)(rand() << 2) + 65000.0f;
                Object[num34].RotateY = bomberdir;
                num23 = bomberdir * (3.14159265f / 180.0f);
                Object[num34].TranslateX = num17 * sin(num23) + num15 * cos(num23);
                Object[num34].TranslateZ = num17 * cos(num23) - num15 * sin(num23);
                Extra[num34].Mode = 2;
                break;
            case 2:
                num21 = sqrt(Object[num34].TranslateX * Object[num34].TranslateX + Object[num34].TranslateZ * Object[num34].TranslateZ);
                if (num21 < 18000.0f)
                {
                    Extra[num34].Count = rand() >> 10;
                    Extra[num34].Mode = 3;
                }
                break;
            case 3:
                if (--Extra[num34].Count == 0)
                {
                    Extra[num34].Count = 32;
                    Extra[num34].Mode = 4;
                }
                break;
            case 4:
                if ((Extra[num34].Count & 7) == 0)
                {
                    Extra[num34].Weapon = 2;
                }
                if (--Extra[num34].Count == 0)
                {
                    Extra[num34].Mode = 5;
                }
                break;
            case 5:
                if (fabs(Object[num34].TranslateX) > 60000.0f || fabs(Object[num34].TranslateZ) > 60000.0f)
                {
                    Object[num34].Visible = 0;
                }
                break;
            }
            resetobjectmatrix(num34);
            Extra[num34].Steer = Extra[num34].Steer * 0.92f + Extra[num34].SteerDir * 0.08f;
            Extra[num34].Pitch = Extra[num34].Pitch * 0.92f + Extra[num34].PitchDir * 0.08f;
            Object[num34].RotateZ = Extra[num34].Steer * 35.0f;
            Object[num34].RotateX += Extra[num34].Pitch;
            Object[num34].RotateY += Extra[num34].Steer;
            if (Object[num34].RotateY > 180.0f)
            {
                Object[num34].RotateY -= 360.0f;
            }
            if (Object[num34].RotateY < -180.0f)
            {
                Object[num34].RotateY += 360.0f;
            }
            rotatez(num34);
            rotatex(num34);
            rotatey(num34);
            Extra[num34].VectorX = Object[num34].Mat7 * -1.0f;
            Extra[num34].VectorY = Object[num34].Mat8 * -1.0f;
            Extra[num34].VectorZ = Object[num34].Mat9 * -1.0f;
            Object[num34].TranslateX += Extra[num34].VectorX * Extra[num34].Velocity;
            Object[num34].TranslateY += Extra[num34].VectorY * Extra[num34].Velocity;
            Object[num34].TranslateZ += Extra[num34].VectorZ * Extra[num34].Velocity;
        }
        for (num34 = 142; num34 <= 153; num34++)
        {
            if (Object[num34].Visible != 1)
            {
                continue;
            }
            switch (Extra[num34].Mode)
            {
            case 0:
                Object[num34].Visible = 0;
                Object[num34 + 12].Visible = 0;
                Object[num34 + 24].Visible = 0;
                break;
            case 1:
                Object[num34].RotateX = 0.0f;
                Object[num34].RotateY = 0.0f;
                Object[num34].RotateZ = 0.0f;
                Object[num34 + 12].Visible = 1;
                Object[num34 + 24].Visible = 1;
                Object[num34 + 12].RotateYInc = 55.0f;
                Object[num34 + 24].RotateXInc = -40.0f;
                Extra[num34].MaxSpeed = 140.0f;
                Extra[num34].Acceleration = 0.0f;
                Extra[num34].Velocity = 140.0f;
                Extra[num34].Alive = 8;
                Extra[num34].Mode = 2;
                Object[num34].TranslateY = (float)(rand() >> 5) + 1500.0f;
                num15 = (float)(rand() >> 1) - 8192.0f;
                num17 = (float)(rand() >> 1) + 32000.0f;
                randomnumber = cobradir;
                if (cobradir == 0)
                {
                    randomnumber = (rand() >> 13) + 1;
                }
                switch (randomnumber)
                {
                case 1:
                    num23 = 180.0f;
                    break;
                case 2:
                    num23 = 0.0f;
                    break;
                case 3:
                    num23 = 90.0f;
                    break;
                case 4:
                    num23 = 270.0f;
                    break;
                }
                Object[num34].RotateY = num23;
                num23 *= 3.14159265f / 180.0f;
                Object[num34].TranslateX = num17 * sin(num23) + num15 * cos(num23);
                Object[num34].TranslateZ = num17 * cos(num23) - num15 * sin(num23);
                break;
            case 2:
                randomnumber = rand() >> 7;
                if (randomnumber == 20 && fabs(Object[num34].TranslateX) < 15000.0f && fabs(Object[num34].TranslateZ) < 15000.0f)
                {
                    Extra[num34].SteerDir = (float)(rand() >> 13) - 1.5f;
                    Extra[num34].Count = (rand() >> 7) + 30;
                    Extra[num34].Mode = 5;
                }
                if (randomnumber == 30)
                {
                    Extra[num34].TranslateY = (float)(rand() >> 5) + 1000.0f;
                    if (Extra[num34].TranslateY > Object[num34].TranslateY)
                    {
                        Extra[num34].ClimbDir = 1.0f;
                    }
                    else
                    {
                        Extra[num34].ClimbDir = -1.0f;
                    }
                    Extra[num34].Mode = 6;
                }
                if (randomnumber >= 40 && randomnumber <= agghelgun)
                {
                    num15 = Object[num34].TranslateX;
                    num17 = Object[num34].TranslateZ;
                    if (!(fabs(num15) > 12000.0f) && !(num17 > 3000.0f) && !(num17 < -12000.0f) && (!(fabs(num15) <= 4000.0f) || !(fabs(num17) <= 4000.0f)) && !(Extra[num34].Velocity < 130.0f))
                    {
                        Extra[num34].TranslateX = 0.0f;
                        Extra[num34].TranslateZ = 0.0f;
                        num18 = Extra[num34].TranslateX - Object[num34].TranslateX;
                        num20 = Extra[num34].TranslateZ - Object[num34].TranslateZ;
                        num23 = 1.0f / sqrt(num18 * num18 + num20 * num20);
                        num20 *= num23;
                        num23 = acos(0.0f - num20) * 57.29578f;
                        if (num18 > 0.0f)
                        {
                            num23 *= -1.0f;
                        }
                        num23 -= Object[num34].RotateY;
                        if (num23 > 180.0f)
                        {
                            num23 -= 360.0f;
                        }
                        if (num23 < -180.0f)
                        {
                            num23 += 360.0f;
                        }
                        Extra[num34].SteerDir = 2.0f;
                        if (num23 < 0.0f)
                        {
                            Extra[num34].SteerDir = -2.0f;
                        }
                        Extra[num34].PitchDir = 25.0f;
                        Extra[num34].Acceleration = -2.0f;
                        Extra[num34].Mode = 11;
                    }
                }
                if (randomnumber >= 50 && randomnumber <= 53 && (fabs(Object[num34].TranslateX) > 10000.0f || fabs(Object[num34].TranslateZ) > 10000.0f) && Extra[num34].Velocity >= 130.0f)
                {
                    Extra[num34].TranslateX = 0.0f;
                    Extra[num34].TranslateZ = 0.0f;
                    num18 = Extra[num34].TranslateX - Object[num34].TranslateX;
                    num20 = Extra[num34].TranslateZ - Object[num34].TranslateZ;
                    num23 = 1.0f / sqrt(num18 * num18 + num20 * num20);
                    num20 *= num23;
                    num23 = acos(0.0f - num20) * 57.29578f;
                    if (num18 > 0.0f)
                    {
                        num23 *= -1.0f;
                    }
                    num23 -= Object[num34].RotateY;
                    if (num23 > 180.0f)
                    {
                        num23 -= 360.0f;
                    }
                    if (num23 < -180.0f)
                    {
                        num23 += 360.0f;
                    }
                    Extra[num34].SteerDir = 2.0f;
                    if (num23 < 0.0f)
                    {
                        Extra[num34].SteerDir = -2.0f;
                    }
                    Extra[num34].Count = 150;
                    Extra[num34].Mode = 9;
                }
                break;
            case 3:
                num18 = Extra[num34].TranslateX - Object[num34].TranslateX;
                num20 = Extra[num34].TranslateZ - Object[num34].TranslateZ;
                num15 = Extra[num34].VectorX;
                num17 = Extra[num34].VectorZ;
                num23 = 1.0f / sqrt(num18 * num18 + num20 * num20);
                num18 *= num23;
                num20 *= num23;
                num23 = 1.0f / sqrt(num15 * num15 + num17 * num17);
                num15 *= num23;
                num17 *= num23;
                num23 = num15 * num18 + num17 * num20;
                if (num23 > 0.98f)
                {
                    Extra[num34].Mode = 4;
                    Extra[num34].SteerDir = 0.0f;
                }
                break;
            case 4:
                if (fabs(Object[num34].TranslateX) < 20000.0f && fabs(Object[num34].TranslateZ) < 20000.0f)
                {
                    Extra[num34].Mode = 2;
                }
                break;
            case 5:
                Extra[num34].Count--;
                if (Extra[num34].Count == 0)
                {
                    Extra[num34].Mode = 2;
                    Extra[num34].SteerDir = 0.0f;
                }
                break;
            case 6:
                if (Object[num34].TranslateY <= Extra[num34].TranslateY)
                {
                    Extra[num34].ClimbDir = 0.0f;
                    Extra[num34].Mode = 2;
                }
                if (Object[num34].TranslateY >= Extra[num34].TranslateY)
                {
                    Extra[num34].ClimbDir = 0.0f;
                    Extra[num34].Mode = 2;
                }
                break;
            case 7:
                Extra[num34].Count--;
                if (Extra[num34].Count == 0)
                {
                    Extra[num34].Count = 60;
                    Extra[num34].Acceleration = 2.0f;
                    Extra[num34].PitchDir = -25.0f;
                    Extra[num34].Mode = 8;
                }
                break;
            case 8:
                Extra[num34].Count--;
                if (Extra[num34].Count == 0)
                {
                    Extra[num34].Mode = 2;
                }
                break;
            case 9:
                Extra[num34].Count--;
                if (Extra[num34].Count == 0)
                {
                    Extra[num34].SteerDir = 0.0f;
                    Extra[num34].Mode = 2;
                    break;
                }
                num18 = Extra[num34].TranslateX - Object[num34].TranslateX;
                num20 = Extra[num34].TranslateZ - Object[num34].TranslateZ;
                num23 = 1.0f / sqrt(num18 * num18 + num20 * num20);
                num18 *= num23;
                num20 *= num23;
                num23 = acos(0.0f - num20) * 57.29578f;
                if (num18 > 0.0f)
                {
                    num23 *= -1.0f;
                }
                num23 -= Object[num34].RotateY;
                if (num23 > 180.0f)
                {
                    num23 -= 360.0f;
                }
                if (num23 < -180.0f)
                {
                    num23 += 360.0f;
                }
                if (fabs(num23) < 0.5f)
                {
                    Extra[num34].SteerDir = 0.0f;
                    Extra[num34].Steer = 0.0f;
                    Extra[num34].Mode = 10;
                    Extra[num34].Count = 34;
                    num20 = 0.0f - num20;
                    Object[num34].RotateY = acos(num20) * 57.29578f;
                    if (num18 > 0.0f)
                    {
                        Object[num34].RotateY = 0.0f - Object[num34].RotateY;
                    }
                    if (Object[num34].RotateY > 180.0f)
                    {
                        Object[num34].RotateY -= 360.0f;
                    }
                    if (Object[num34].RotateY < -180.0f)
                    {
                        Object[num34].RotateY += 360.0f;
                    }
                }
                else if (fabs(num23) < 32.0f)
                {
                    Extra[num34].Steer = num23 * 0.0625f;
                }
                break;
            case 10:
                if ((Extra[num34].Count & 7) == 0)
                {
                    Extra[num34].Weapon = 2;
                }
                if (--Extra[num34].Count == 0)
                {
                    Extra[num34].Mode = 2;
                }
                break;
            case 11:
                num18 = Extra[num34].TranslateX - Object[num34].TranslateX;
                num20 = Extra[num34].TranslateZ - Object[num34].TranslateZ;
                num23 = 1.0f / sqrt(num18 * num18 + num20 * num20);
                num18 *= num23;
                num20 *= num23;
                num23 = acos(0.0f - num20) * 57.29578f;
                if (num18 > 0.0f)
                {
                    num23 *= -1.0f;
                }
                num23 -= Object[num34].RotateY;
                if (num23 > 180.0f)
                {
                    num23 -= 360.0f;
                }
                if (num23 < -180.0f)
                {
                    num23 += 360.0f;
                }
                if (fabs(num23) < 0.5f)
                {
                    Extra[num34].SteerDir = 0.0f;
                    Extra[num34].Steer = 0.0f;
                    Extra[num34].Mode = 12;
                    Extra[num34].Count = (rand() >> 9) + 60;
                    num20 = 0.0f - num20;
                    Object[num34].RotateY = acos(num20) * 57.29578f;
                    if (num18 > 0.0f)
                    {
                        Object[num34].RotateY = 0.0f - Object[num34].RotateY;
                    }
                    if (Object[num34].RotateY > 180.0f)
                    {
                        Object[num34].RotateY -= 360.0f;
                    }
                    if (Object[num34].RotateY < -180.0f)
                    {
                        Object[num34].RotateY += 360.0f;
                    }
                }
                else if (fabs(num23) < 32.0f)
                {
                    Extra[num34].Steer = num23 * 0.0625f;
                }
                break;
            case 12:
                if (--Extra[num34].Count == 0)
                {
                    Extra[num34].TranslateX = (float)(rand() >> 7) - 128.0f;
                    Extra[num34].TranslateY = (float)(rand() >> 7) + 672.0f;
                    Extra[num34].TranslateZ = (float)(rand() >> 7) - 128.0f;
                    Extra[num34].Count = (rand() >> 10) + 16;
                    Extra[num34].Mode = 13;
                }
                break;
            case 13:
                if ((Extra[num34].Count & 3) == 0)
                {
                    Extra[num34].Weapon = 1;
                }
                if (--Extra[num34].Count == 0)
                {
                    Extra[num34].Count = 60;
                    Extra[num34].Acceleration = 2.0f;
                    Extra[num34].PitchDir = -25.0f;
                    Extra[num34].Mode = 8;
                }
                break;
            case 14:
                Extra[num34].Acceleration = -1.0f;
                Extra[num34].ClimbDir = -1.0f;
                Extra[num34].SteerDir = rand() >> 13;
                Extra[num34].PitchDir = (rand() >> 10) - 16;
                Extra[num34].Mode = 15;
                Extra[num34].Gravity = 0.0f;
                break;
            case 15:
                if (framecount2 == 0)
                {
                    SmokeB[trailbfifo].Visible = 1;
                    SmokeB[trailbfifo].TranslateX = Object[num34].TranslateX + (float)((rand() >> 8) - 64);
                    SmokeB[trailbfifo].TranslateY = Object[num34].TranslateY + (float)((rand() >> 9) - 32);
                    SmokeB[trailbfifo].TranslateZ = Object[num34].TranslateZ + (float)((rand() >> 8) - 64);
                    SmokeB[trailbfifo].ScaleX = 0.4f;
                    SmokeB[trailbfifo].ScaleY = 0.4f;
                    SmokeB[trailbfifo].Shade = 1.0f;
                    if (++trailbfifo > 119)
                    {
                        trailbfifo = 0;
                    }
                    smokecountb[trailbfifo] = 0;
                }
                Object[num34 + 12].RotateYInc -= 0.25f;
                if (Object[num34 + 12].RotateYInc < 20.0f)
                {
                    Object[num34 + 12].RotateYInc = 20.0f;
                }
                Extra[num34].Gravity--;
                Object[num34].TranslateY += Extra[num34].Gravity;
                num23 = 0.0f;
                if (fabs(Object[num34].TranslateX) < 15000.0f && fabs(Object[num34].TranslateZ) < 15000.0f)
                {
                    hmapx = (int)((Object[num34].TranslateX + 15000.0f) * 0.05f);
                    hmapz = (int)((Object[num34].TranslateZ + 15000.0f) * 0.05f);
                    hdata = H(hmapx + hmapz * 1501);
                    num23 = (float)hdata * 8.0f;
                }
                if (Object[num34].TranslateY < num23 + 200.0f)
                {
                    Object[num34].Visible = 0;
                    Object[num34 + 12].Visible = 0;
                    Object[num34 + 24].Visible = 0;
                    if (fabs(Object[num34].TranslateX) < 300.0f && fabs(Object[num34].TranslateZ) < 300.0f)
                    {
                        shakey = 2.0f;
                        damage -= 5;
                    }
                    ExplodeObjectGround(num34, 40, Object[num34].TranslateX, Object[num34].TranslateY, Object[num34].TranslateZ);
                    craash = num34;
                    percentage -= 10.0f;
                    if (sound == 1)
                    {
                        num15 = fabs(Object[num34].TranslateZ);
                        num17 = fabs(Object[num34].TranslateZ);
                        num41 = ((!(num15 > num17)) ? ((int)(num17 * -0.15f)) : ((int)(num15 * -0.15f)));
                        IDirectSoundBuffer_SetVolume(DSndBuf[62], num41);
                        IDirectSoundBuffer_Play(DSndBuf[62], 0, 0, 0);
                    }
                }
                break;
            }
            resetobjectmatrix(num34);
            Extra[num34].Steer = Extra[num34].Steer * 0.95f + Extra[num34].SteerDir * 0.05f;
            Extra[num34].Pitch = Extra[num34].Pitch * 0.95f + Extra[num34].PitchDir * 0.05f;
            if ((Extra[num34].Mode < 9 || Extra[num34].Mode > 10) && fabs(Extra[num34].Pitch) > 22.0f)
            {
                Extra[num34].PitchDir = 0.0f;
            }
            Object[num34].RotateX = Extra[num34].Velocity * -0.05f + Extra[num34].Pitch;
            Extra[num34].RotateY = Object[num34].RotateY;
            Object[num34].RotateY += Extra[num34].Steer;
            if (Object[num34].RotateY > 180.0f)
            {
                Object[num34].RotateY -= 360.0f;
            }
            if (Object[num34].RotateY < -180.0f)
            {
                Object[num34].RotateY += 360.0f;
            }
            Object[num34].RotateZ = (Object[num34].RotateY - Extra[num34].RotateY) * Extra[num34].Velocity * 0.215f;
            if (Extra[num34].Velocity < 30.0f)
            {
                num9 = sin(floatcount1 * (3.14159265f / 180.0f));
                num10 = sin(floatcount2 * (3.14159265f / 180.0f));
                num11 = sin(floatcount3 * (3.14159265f / 180.0f));
                num12 = sin(floatcount4 * (3.14159265f / 180.0f));
                num23 = 1.0f / (Extra[num34].Velocity + 1.0f);
                Object[num34].RotateZ += (num11 + num12) * num23 * 2.0f;
                Object[num34].RotateX += (num9 + num11 + num10) * num23 * 1.5f;
                Object[num34].TranslateY += (num9 + num10) * num23 * 2.0f;
                Object[num34].TranslateX += (num9 + num11) * num23 * 2.0f;
                Object[num34].TranslateZ += (num10 + num11) * num23 * 2.0f;
            }
            rotatez(num34);
            rotatex(num34);
            rotatey(num34);
            Extra[num34].VectorX = Object[num34].Mat7 * -1.0f;
            Extra[num34].VectorY = Object[num34].Mat8 * -1.0f;
            Extra[num34].VectorZ = Object[num34].Mat9 * -1.0f;
            Extra[num34].Velocity += Extra[num34].Acceleration;
            if (Extra[num34].Velocity > Extra[num34].MaxSpeed)
            {
                Extra[num34].Velocity = Extra[num34].MaxSpeed;
                Extra[num34].Acceleration = 0.0f;
            }
            if (Extra[num34].Velocity < 0.0f)
            {
                Extra[num34].Velocity = 0.0f;
                Extra[num34].Acceleration = 0.0f;
            }
            Object[num34].TranslateX += Extra[num34].VectorX * Extra[num34].Velocity;
            Extra[num34].Climb = Extra[num34].Climb * 0.9f + Extra[num34].ClimbDir * 0.1f;
            Object[num34].TranslateY += Extra[num34].VectorY * Extra[num34].Climb;
            Object[num34].TranslateZ += Extra[num34].VectorZ * Extra[num34].Velocity;
            if (Extra[num34].Mode == 2 && (fabs(Object[num34].TranslateX) > 20000.0f || fabs(Object[num34].TranslateZ) > 20000.0f))
            {
                Extra[num34].Mode = 3;
                randomnumber = rand();
                if (randomnumber > 16384)
                {
                    Extra[num34].SteerDir = 2.0f;
                }
                else
                {
                    Extra[num34].SteerDir = -2.0f;
                }
                Extra[num34].TranslateX = (float)(rand() >> 4) - 1024.0f;
                Extra[num34].TranslateZ = (float)(rand() >> 4) - 1024.0f;
            }
        }
        for (num34 = 178; num34 <= 185; num34++)
        {
            if (Object[num34].Visible != 1)
            {
                continue;
            }
            switch (Extra[num34].Mode)
            {
            case 0:
                Object[num34].Visible = 0;
                Object[num34 + 8].Visible = 0;
                Object[num34 + 16].Visible = 0;
                Object[num34 + 24].Visible = 0;
                break;
            case 1:
                Object[num34].RotateX = 0.0f;
                Object[num34].RotateY = 0.0f;
                Object[num34].RotateZ = 0.0f;
                Object[num34 + 8].RotateX = 0.0f;
                Object[num34 + 8].Visible = 1;
                Object[num34 + 16].Visible = 1;
                Object[num34 + 24].Visible = 1;
                Object[num34 + 16].RotateYInc = 25.0f;
                Object[num34 + 24].RotateXInc = -40.0f;
                Extra[num34].MaxSpeed = 140.0f;
                Extra[num34].Acceleration = 0.0f;
                Extra[num34].Velocity = 140.0f;
                Extra[num34].Alive = 8;
                Extra[num34].Mode = 2;
                Object[num34].TranslateY = (float)(rand() >> 6) + 2500.0f;
                num15 = (float)(rand() >> 1) - 8192.0f;
                num17 = (float)(rand() >> 1) + 32000.0f;
                randomnumber = heldir;
                if (heldir == 0)
                {
                    randomnumber = (rand() >> 13) + 1;
                }
                switch (randomnumber)
                {
                case 1:
                    num23 = 180.0f;
                    break;
                case 2:
                    num23 = 0.0f;
                    break;
                case 3:
                    num23 = 90.0f;
                    break;
                case 4:
                    num23 = 270.0f;
                    break;
                }
                Object[num34].RotateY = num23;
                num23 *= 3.14159265f / 180.0f;
                Object[num34].TranslateX = num17 * sin(num23) + num15 * cos(num23);
                Object[num34].TranslateZ = num17 * cos(num23) - num15 * sin(num23);
                break;
            case 2:
                num40 = 0;
                do
                {
                    num36 = 0;
                    do
                    {
                        num32 = (rand() >> 6) * 40 - 10240;
                        num33 = (rand() >> 6) * 40 - 10240;
                        num15 = ((num32 <= 0) ? ((float)(num32 - 2500)) : ((float)(num32 + 2500)));
                        num17 = ((num33 <= 0) ? ((float)(num33 - 2500)) : ((float)(num33 + 2500)));
                        hmapx = (int)((num15 + 15000.0f) * 0.05f);
                        hmapz = (int)((num17 + 15000.0f) * 0.05f);
                        hdata = M(hmapx + hmapz * 1501);
                        if (hdata < 32)
                        {
                            num36 = 1;
                        }
                    }
                    while (num36 == 0);
                    Extra[num34].TranslateX = num15;
                    Extra[num34].TranslateZ = num17;
                    if (num34 == 178)
                    {
                        num40 = 1;
                        continue;
                    }
                    num40 = 1;
                    for (num35 = 178; num35 < num34; num35++)
                    {
                        num18 = Extra[num35].TranslateX - num15;
                        num20 = Extra[num35].TranslateZ - num17;
                        num21 = sqrt(num18 * num18 + num20 * num20);
                        if (num21 < 1000.0f)
                        {
                            num40 = 0;
                        }
                    }
                }
                while (num40 == 0);
                Extra[num34].Mode = 3;
                break;
            case 3:
                if (fabs(Object[num34].TranslateX) < 20000.0f && fabs(Object[num34].TranslateZ) < 20000.0f)
                {
                    Extra[num34].Mode = 4;
                }
                break;
            case 4:
                num18 = Extra[num34].TranslateX - Object[num34].TranslateX;
                num20 = Extra[num34].TranslateZ - Object[num34].TranslateZ;
                if (fabs(num18) < 4800.0f || fabs(num20) < 4800.0f)
                {
                    num20 /= num23;
                    num23 = acos(0.0f - num20) * 57.29578f;
                    if (num18 > 0.0f)
                    {
                        num23 *= -1.0f;
                    }
                    num23 -= Object[num34].RotateY;
                    if (num23 > 180.0f)
                    {
                        num23 -= 360.0f;
                    }
                    if (num23 < -180.0f)
                    {
                        num23 += 360.0f;
                    }
                    Extra[num34].SteerDir = 2.0f;
                    if (num23 < 0.0f)
                    {
                        Extra[num34].SteerDir = -2.0f;
                    }
                    Extra[num34].Count = 1;
                    Extra[num34].Mode = 5;
                }
                break;
            case 5:
                num18 = Extra[num34].TranslateX - Object[num34].TranslateX;
                num20 = Extra[num34].TranslateZ - Object[num34].TranslateZ;
                num23 = sqrt(num18 * num18 + num20 * num20);
                if (num23 < 4830.0f)
                {
                    if (Extra[num34].Count == 1)
                    {
                        Extra[num34].Acceleration = -2.0f;
                        Extra[num34].PitchDir = 25.0f;
                        Extra[num34].ClimbDir = -2.3f;
                        Extra[num34].Count = 0;
                    }
                    num16 = 0.0f;
                    if (fabs(Object[num34].TranslateX) < 15000.0f && fabs(Object[num34].TranslateZ) < 15000.0f)
                    {
                        hmapx = (int)((Object[num34].TranslateX + 15000.0f) * 0.05f);
                        hmapz = (int)((Object[num34].TranslateZ + 15000.0f) * 0.05f);
                        hdata = H(hmapx + hmapz * 1501);
                        num16 = (float)hdata * 8.0f;
                    }
                    num16 = Object[num34].TranslateY - num16;
                    if (num16 < 700.0f)
                    {
                        Extra[num34].ClimbDir = -0.25f;
                        Extra[num34].SteerDir = 0.0f;
                        Extra[num34].Steer = 0.0f;
                        Extra[num34].Mode = 6;
                        break;
                    }
                }
                num20 /= num23;
                num23 = acos(0.0f - num20) * 57.29578f;
                if (num18 > 0.0f)
                {
                    num23 *= -1.0f;
                }
                num23 -= Object[num34].RotateY;
                if (num23 > 180.0f)
                {
                    num23 -= 360.0f;
                }
                if (num23 < -180.0f)
                {
                    num23 += 360.0f;
                }
                if (fabs(num23) < 0.5f)
                {
                    Extra[num34].SteerDir = 0.0f;
                    Extra[num34].Steer = 0.0f;
                    Extra[num34].Mode = 6;
                    num20 = 0.0f - num20;
                    Object[num34].RotateY = acos(num20) * 57.29578f;
                    if (num18 > 0.0f)
                    {
                        Object[num34].RotateY = 0.0f - Object[num34].RotateY;
                    }
                    if (Object[num34].RotateY > 180.0f)
                    {
                        Object[num34].RotateY -= 360.0f;
                    }
                    if (Object[num34].RotateY < -180.0f)
                    {
                        Object[num34].RotateY += 360.0f;
                    }
                }
                else
                {
                    if (!(fabs(num23) < 32.0f))
                    {
                        break;
                    }
                    num23 *= 0.0625f;
                    num19 = num23 - Extra[num34].Steer;
                    if (fabs(num19) > 0.125f)
                    {
                        if (num19 > 0.0f)
                        {
                            Extra[num34].Steer += 0.125f;
                        }
                        else
                        {
                            Extra[num34].Steer -= 0.125f;
                        }
                    }
                    else
                    {
                        Extra[num34].Steer = num23;
                    }
                }
                break;
            case 6:
                num18 = Extra[num34].TranslateX - Object[num34].TranslateX;
                num20 = Extra[num34].TranslateZ - Object[num34].TranslateZ;
                num23 = sqrt(num18 * num18 + num20 * num20);
                if (num23 < 4830.0f)
                {
                    if (Extra[num34].Count == 1)
                    {
                        Extra[num34].Acceleration = -2.0f;
                        Extra[num34].PitchDir = 25.0f;
                        Extra[num34].ClimbDir = -2.3f;
                        Extra[num34].Count = 0;
                    }
                    num16 = 0.0f;
                    if (fabs(Object[num34].TranslateX) < 15000.0f && fabs(Object[num34].TranslateZ) < 15000.0f)
                    {
                        hmapx = (int)((Object[num34].TranslateX + 15000.0f) * 0.05f);
                        hmapz = (int)((Object[num34].TranslateZ + 15000.0f) * 0.05f);
                        hdata = H(hmapx + hmapz * 1501);
                        num16 = (float)hdata * 8.0f;
                    }
                    num23 = Object[num34].TranslateY - num16;
                    if (num23 < 338.0f)
                    {
                        Object[num34].TranslateY = num16 + 338.0f;
                        Extra[num34].Count = 90;
                        Extra[num34].Velocity = 0.0f;
                        Extra[num34].ClimbDir = 0.0f;
                        Extra[num34].Climb = 0.0f;
                        Extra[num34].Mode = 7;
                    }
                    else if (num23 < 700.0f)
                    {
                        Extra[num34].ClimbDir = -0.25f;
                    }
                }
                break;
            case 7:
                Object[num34 + 8].RotateX += 2.0f;
                if (Object[num34 + 8].RotateX >= 35.0f)
                {
                    Extra[num34].Mode = 8;
                    num17 = 290.0f;
                    for (num35 = 0; num35 <= 5; num35++)
                    {
                        Object[soldierfifo].Visible = 1;
                        Object[soldierfifo].TranslateY = Object[num34].TranslateY - 270.0f;
                        Object[soldierfifo].TranslateX = Object[num34].TranslateX - Extra[num34].VectorX * num17;
                        Object[soldierfifo].TranslateZ = Object[num34].TranslateZ - Extra[num34].VectorZ * num17;
                        Extra[soldierfifo].VectorX = 0.0f - Extra[num34].VectorX;
                        Extra[soldierfifo].VectorZ = 0.0f - Extra[num34].VectorZ;
                        Extra[soldierfifo].Count = (int)num17 - 310;
                        Extra[soldierfifo].Velocity = 6.0f;
                        Extra[soldierfifo].Mode = 5;
                        num17 -= 80.0f;
                        soldierfifo++;
                    }
                }
                break;
            case 8:
                if (--Extra[num34].Count == 0)
                {
                    Extra[num34].Mode = 9;
                }
                break;
            case 9:
                Object[num34 + 8].RotateX -= 2.0f;
                if (Object[num34 + 8].RotateX <= 0.0f)
                {
                    Extra[num34].ClimbDir = 1.0f;
                    Extra[num34].Mode = 10;
                }
                break;
            case 10:
                if (Object[num34].TranslateY > 1500.0f)
                {
                    Extra[num34].SteerDir = 1.0f;
                    if (Object[num34].RotateY > 0.0f)
                    {
                        Extra[num34].SteerDir = -1.0f;
                    }
                    Extra[num34].Acceleration = 2.0f;
                    Extra[num34].PitchDir = -25.0f;
                    Extra[num34].Mode = 11;
                }
                break;
            case 11:
                if (Object[num34].TranslateY > 4000.0f)
                {
                    Extra[num34].SteerDir = 0.0f;
                    Extra[num34].ClimbDir = 0.0f;
                    Extra[num34].Mode = 12;
                }
                break;
            case 12:
                if (fabs(Object[num34].TranslateX) > 60000.0f || fabs(Object[num34].TranslateZ) > 60000.0f)
                {
                    Extra[num34].Mode = 0;
                }
                break;
            case 13:
                Extra[num34].Acceleration = -1.0f;
                Extra[num34].ClimbDir = -1.0f;
                Extra[num34].SteerDir = rand() >> 13;
                Extra[num34].PitchDir = (rand() >> 10) - 16;
                Extra[num34].Mode = 14;
                Extra[num34].Gravity = 0.0f;
                break;
            case 14:
                if (framecount2 == 0)
                {
                    SmokeB[trailbfifo].Visible = 1;
                    SmokeB[trailbfifo].TranslateX = Object[num34].TranslateX + (float)((rand() >> 8) - 64);
                    SmokeB[trailbfifo].TranslateY = Object[num34].TranslateY + (float)((rand() >> 9) - 32);
                    SmokeB[trailbfifo].TranslateZ = Object[num34].TranslateZ + (float)((rand() >> 8) - 64);
                    SmokeB[trailbfifo].ScaleX = 0.4f;
                    SmokeB[trailbfifo].ScaleY = 0.4f;
                    SmokeB[trailbfifo].Shade = 1.0f;
                    if (++trailbfifo > 119)
                    {
                        trailbfifo = 0;
                    }
                    smokecountb[trailbfifo] = 0;
                }
                Object[num34 + 16].RotateYInc -= 0.25f;
                if (Object[num34 + 16].RotateYInc < 20.0f)
                {
                    Object[num34 + 16].RotateYInc = 20.0f;
                }
                Extra[num34].Gravity--;
                Object[num34].TranslateY += Extra[num34].Gravity;
                num23 = 0.0f;
                if (fabs(Object[num34].TranslateX) < 15000.0f && fabs(Object[num34].TranslateZ) < 15000.0f)
                {
                    hmapx = (int)((Object[num34].TranslateX + 15000.0f) * 0.05f);
                    hmapz = (int)((Object[num34].TranslateZ + 15000.0f) * 0.05f);
                    hdata = H(hmapx + hmapz * 1501);
                    num23 = (float)hdata * 8.0f;
                }
                if (Object[num34].TranslateY < num23 + 300.0f)
                {
                    Extra[num34].Alive = 0;
                    Object[num34].Visible = 0;
                    Object[num34 + 8].Visible = 0;
                    Object[num34 + 16].Visible = 0;
                    Object[num34 + 24].Visible = 0;
                    ExplodeObjectGround(num34, 40, Object[num34].TranslateX, Object[num34].TranslateY, Object[num34].TranslateZ);
                    craash = num34;
                    if (sound == 1)
                    {
                        num15 = fabs(Object[num34].TranslateZ);
                        num17 = fabs(Object[num34].TranslateZ);
                        num41 = ((!(num15 > num17)) ? ((int)(num17 * -0.15f)) : ((int)(num15 * -0.15f)));
                        IDirectSoundBuffer_SetVolume(DSndBuf[62], num41);
                        IDirectSoundBuffer_Play(DSndBuf[62], 0, 0, 0);
                    }
                }
                break;
            }
            resetobjectmatrix(num34);
            Extra[num34].Steer = Extra[num34].Steer * 0.95f + Extra[num34].SteerDir * 0.05f;
            Extra[num34].Pitch = Extra[num34].Pitch * 0.95f + Extra[num34].PitchDir * 0.05f;
            if (fabs(Extra[num34].Pitch) > 22.0f)
            {
                Extra[num34].PitchDir = 0.0f;
            }
            Object[num34].RotateX = Extra[num34].Velocity * -0.05f + Extra[num34].Pitch;
            Extra[num34].RotateY = Object[num34].RotateY;
            Object[num34].RotateY += Extra[num34].Steer;
            if (Object[num34].RotateY > 180.0f)
            {
                Object[num34].RotateY -= 360.0f;
            }
            if (Object[num34].RotateY < -180.0f)
            {
                Object[num34].RotateY += 360.0f;
            }
            Object[num34].RotateZ = (Object[num34].RotateY - Extra[num34].RotateY) * 30.0f;
            if (Extra[num34].Velocity < 30.0f && (Extra[num34].Mode < 7 || Extra[num34].Mode > 9))
            {
                num9 = sin(floatcount1 * (3.14159265f / 180.0f));
                num10 = sin(floatcount2 * (3.14159265f / 180.0f));
                num11 = sin(floatcount3 * (3.14159265f / 180.0f));
                num12 = sin(floatcount4 * (3.14159265f / 180.0f));
                num23 = 1.0f / (Extra[num34].Velocity + 1.0f);
                Object[num34].RotateZ += (num11 + num12) * num23 * 2.0f;
                Object[num34].RotateX += (num9 + num11 + num10) * num23;
                Object[num34].TranslateY += (num9 + num10) * num23 * 2.0f;
                Object[num34].TranslateX += (num9 + num11) * num23 * 2.0f;
                Object[num34].TranslateZ += (num10 + num11) * num23 * 2.0f;
            }
            rotatez(num34);
            rotatex(num34);
            rotatey(num34);
            Extra[num34].VectorX = Object[num34].Mat7 * -1.0f;
            Extra[num34].VectorY = Object[num34].Mat8 * -1.0f;
            Extra[num34].VectorZ = Object[num34].Mat9 * -1.0f;
            Extra[num34].Velocity += Extra[num34].Acceleration;
            if (Extra[num34].Velocity > Extra[num34].MaxSpeed)
            {
                Extra[num34].Velocity = Extra[num34].MaxSpeed;
                Extra[num34].Acceleration = 0.0f;
            }
            if (Extra[num34].Velocity < 0.0f)
            {
                Extra[num34].Velocity = 0.0f;
                Extra[num34].Acceleration = 0.0f;
            }
            Object[num34].TranslateX += Extra[num34].VectorX * Extra[num34].Velocity;
            Extra[num34].Climb = Extra[num34].Climb * 0.9f + Extra[num34].ClimbDir;
            Object[num34].TranslateY += Extra[num34].Climb;
            Object[num34].TranslateZ += Extra[num34].VectorZ * Extra[num34].Velocity;
        }
        for (num34 = 294; num34 <= 357; num34++)
        {
            if (Object[num34].Visible == 1)
            {
                num23 = 0.0f - Object[num34].RotateX;
                Extra[num34].Gravity = Extra[num34].Gravity * 0.992f + num23 * 0.008f;
                Object[num34].RotateX += Extra[num34].Gravity;
                Object[num34].TranslateY -= 10.0f;
            }
        }
        for (num34 = 454; num34 <= 469; num34++)
        {
            if (Object[num34].Visible == 1 && Extra[num34].Mode == 0)
            {
                num36 = Object[num34].Parent;
                num15 = Object[num36].TranslateX;
                num16 = Object[num36].TranslateY;
                num17 = Object[num36].TranslateZ;
                hmapx = (int)((num15 + 15000.0f) * 0.05f);
                hmapz = (int)((num17 + 15000.0f) * 0.05f);
                hdata = H(hmapx + hmapz * 1501);
                num23 = (float)hdata * 8.0f;
                if (num16 - 300.0f < num23)
                {
                    Object[num36].Visible = 0;
                    Object[num34].Parent = -1;
                    Object[num34].TranslateX = num15;
                    Object[num34].TranslateZ = num17;
                    Object[num34].TranslateY = num23;
                    Object[num34].Visible = 0;
                }
            }
        }
        num35 = 85;
        for (num34 = 358; num34 <= 453; num34++)
        {
            if (Object[num34].Visible == 1)
            {
                switch (Extra[num34].Mode)
                {
                case 0:
                    if (camerax > 20.0f)
                    {
                        Object[num34].Visible = 0;
                    }
                    break;
                case 1:
                    num36 = Object[num34].Parent;
                    num15 = Object[num36].TranslateX;
                    num16 = Object[num36].TranslateY;
                    num17 = Object[num36].TranslateZ;
                    hmapx = (int)((num15 + 15000.0f) * 0.05f);
                    hmapz = (int)((num17 + 15000.0f) * 0.05f);
                    hdata = H(hmapx + hmapz * 1501);
                    num23 = (float)hdata * 8.0f;
                    if (num16 - 300.0f < num23)
                    {
                        Object[num36].Visible = 0;
                        Object[num34].Parent = -1;
                        Object[num34].TranslateX = num15;
                        Object[num34].TranslateZ = num17;
                        Object[num34].TranslateY = num23;
                        Extra[num34].Mode = 2;
                    }
                    Object[num34].RotateY = cameray - Object[num36].RotateY;
                    Texture[num35].frame = 230;
                    break;
                case 2:
                    if (++Texture[num35].frame > 239)
                    {
                        Texture[num35].frame = 87;
                        Extra[num34].Mode = 17;
                    }
                    break;
                case 5:
                    Texture[num35].frame = 87;
                    if (Extra[num34].Count >= 6)
                    {
                        Object[num34].TranslateY -= 2.6f;
                        hmapx = (int)((Object[num34].TranslateX + 15000.0f) * 0.05f);
                        hmapz = (int)((Object[num34].TranslateZ + 15000.0f) * 0.05f);
                        hdata = H(hmapx + hmapz * 1501);
                        num23 = (float)hdata * 8.0f;
                        if (Object[num34].TranslateY < num23)
                        {
                            Extra[num34].Mode = 17;
                        }
                    }
                    else
                    {
                        Extra[num34].Count += 6;
                    }
                    break;
                case 9:
                    Texture[num35].frame = 87;
                    if (Extra[num34].Count >= 6)
                    {
                        Object[num34].TranslateY -= 2.4f;
                        hmapx = (int)((Object[num34].TranslateX + 15000.0f) * 0.05f);
                        hmapz = (int)((Object[num34].TranslateZ + 15000.0f) * 0.05f);
                        hdata = H(hmapx + hmapz * 1501);
                        num23 = (float)hdata * 8.0f;
                        if (Object[num34].TranslateY < num23)
                        {
                            Extra[num34].Mode = 17;
                        }
                    }
                    else
                    {
                        Extra[num34].Count += 6;
                    }
                    break;
                case 17:
                    num18 = Object[num34].TranslateX;
                    num20 = Object[num34].TranslateZ;
                    num21 = sqrt(num18 * num18 + num20 * num20);
                    if (num21 < 2500.0f)
                    {
                        num15 = 0.0f;
                        num17 = 0.0f;
                    }
                    else
                    {
                        num15 = (float)(rand() >> 3) - 2048.0f;
                        num17 = (float)(rand() >> 3) - 2048.0f;
                    }
                    num9 = num15 - num18;
                    num10 = num17 - num20;
                    num23 = 1.0f / sqrt(num9 * num9 + num10 * num10);
                    Extra[num34].VectorX = num9 * num23;
                    Extra[num34].VectorZ = num10 * num23;
                    Extra[num34].Velocity = 4.0f;
                    Extra[num34].Mode = 19;
                    if (fabs(Object[num34].TranslateX) > 2500.0f || fabs(Object[num34].TranslateZ) > 2500.0f)
                    {
                        Extra[num34].Mode = 18;
                    }
                    if (fabs(Object[num34].TranslateX) < 1200.0f && fabs(Object[num34].TranslateZ) < 1200.0f)
                    {
                        Extra[num34].Mode = 20;
                    }
                    if (++Texture[num35].frame > 92)
                    {
                        Texture[num35].frame = 79;
                    }
                    break;
                case 18:
                    if (fabs(Object[num34].TranslateX) < 2500.0f && fabs(Object[num34].TranslateZ) < 2500.0f)
                    {
                        Extra[num34].Mode = 17;
                    }
                    if (++Texture[num35].frame > 92)
                    {
                        Texture[num35].frame = 79;
                    }
                    break;
                case 19:
                    if (++Texture[num35].frame > 92)
                    {
                        Texture[num35].frame = 79;
                    }
                    if (fabs(Object[num34].TranslateX) < 1200.0f && fabs(Object[num34].TranslateZ) < 1200.0f)
                    {
                        Extra[num34].Mode = 17;
                        break;
                    }
                    randomnumber = rand() >> 11;
                    if (Texture[num35].frame == 88)
                    {
                        if (randomnumber == 2)
                        {
                            Texture[num35].frame = 14;
                            Extra[num34].Mode = 21;
                        }
                        if (randomnumber == 4)
                        {
                            Texture[num35].frame = 1;
                            Extra[num34].Mode = 22;
                        }
                        if (randomnumber == 6)
                        {
                            Texture[num35].frame = 125;
                            Extra[num34].Velocity = 0.0f;
                            Extra[num34].Mode = 29;
                        }
                    }
                    break;
                case 20:
                    if (++Texture[num35].frame > 92)
                    {
                        Texture[num35].frame = 79;
                    }
                    num18 = Object[num34].TranslateX;
                    num20 = Object[num34].TranslateZ;
                    num21 = sqrt(num18 * num18 + num20 * num20);
                    if (num21 < 700.0f)
                    {
                        Extra[num34].Velocity = 0.0f;
                        Extra[num34].Mode = 36;
                        break;
                    }
                    randomnumber = rand() >> 11;
                    if (Texture[num35].frame == 88)
                    {
                        if (randomnumber == 1)
                        {
                            Texture[num35].frame = 14;
                            Extra[num34].Mode = 21;
                        }
                        if (randomnumber == 3)
                        {
                            Texture[num35].frame = 1;
                            Extra[num34].Mode = 22;
                        }
                        if (randomnumber == 5)
                        {
                            Texture[num35].frame = 125;
                            Extra[num34].Velocity = 0.0f;
                            Extra[num34].Mode = 29;
                        }
                        if (randomnumber == 9)
                        {
                            Texture[num35].frame = 118;
                            Extra[num34].Velocity = 0.0f;
                            Extra[num34].Mode = 32;
                        }
                        if (randomnumber == 13)
                        {
                            Texture[num35].frame = 93;
                            Extra[num34].Velocity = 0.0f;
                            Extra[num34].Mode = 35;
                        }
                    }
                    break;
                case 21:
                    if (++Texture[num35].frame > 19)
                    {
                        if (rand() < 10000)
                        {
                            Texture[num35].frame = 51;
                            Extra[num34].Mode = 23;
                        }
                        else
                        {
                            Texture[num35].frame = 27;
                            Extra[num34].Velocity = 8.0f;
                            Extra[num34].Mode = 25;
                        }
                    }
                    break;
                case 22:
                    if (++Texture[num35].frame > 6)
                    {
                        if (rand() < 10000)
                        {
                            Texture[num35].frame = 65;
                            Extra[num34].Mode = 24;
                        }
                        else
                        {
                            Texture[num35].frame = 39;
                            Extra[num34].Velocity = 8.0f;
                            Extra[num34].Mode = 26;
                        }
                    }
                    break;
                case 23:
                    num15 = Object[num34].TranslateX;
                    num17 = Object[num34].TranslateZ;
                    num23 = 1.0f / sqrt(num15 * num15 + num17 * num17);
                    num18 = fabs(num15 * num23);
                    num20 = fabs(num17 * num23);
                    num23 = num18;
                    num18 = num20;
                    num20 = num23;
                    if (num17 > 0.0f)
                    {
                        num18 = 0.0f - num18;
                    }
                    if (num15 < 0.0f)
                    {
                        num20 = 0.0f - num20;
                    }
                    Extra[num34].VectorX = num18;
                    Extra[num34].VectorZ = num20;
                    if (Texture[num35].frame == 64 && rand() > 28000)
                    {
                        Texture[num35].frame = 21;
                        Extra[num34].Mode = 27;
                    }
                    else if (++Texture[num35].frame > 64)
                    {
                        Texture[num35].frame = 51;
                    }
                    break;
                case 24:
                    num15 = Object[num34].TranslateX;
                    num17 = Object[num34].TranslateZ;
                    num23 = 1.0f / sqrt(num15 * num15 + num17 * num17);
                    num18 = fabs(num15 * num23);
                    num20 = fabs(num17 * num23);
                    num23 = num18;
                    num18 = num20;
                    num20 = num23;
                    if (num17 < 0.0f)
                    {
                        num18 = 0.0f - num18;
                    }
                    if (num15 > 0.0f)
                    {
                        num20 = 0.0f - num20;
                    }
                    Extra[num34].VectorX = num18;
                    Extra[num34].VectorZ = num20;
                    if (Texture[num35].frame == 78 && rand() > 28000)
                    {
                        Texture[num35].frame = 8;
                        Extra[num34].Mode = 28;
                    }
                    else if (++Texture[num35].frame > 78)
                    {
                        Texture[num35].frame = 65;
                    }
                    break;
                case 25:
                    num15 = Object[num34].TranslateX;
                    num17 = Object[num34].TranslateZ;
                    num23 = 1.0f / sqrt(num15 * num15 + num17 * num17);
                    num18 = fabs(num15 * num23);
                    num20 = fabs(num17 * num23);
                    num23 = num18;
                    num18 = num20;
                    num20 = num23;
                    if (num17 > 0.0f)
                    {
                        num18 = 0.0f - num18;
                    }
                    if (num15 < 0.0f)
                    {
                        num20 = 0.0f - num20;
                    }
                    Extra[num34].VectorX = num18;
                    Extra[num34].VectorZ = num20;
                    if (Texture[num35].frame == 30 && rand() > 28000)
                    {
                        Texture[num35].frame = 21;
                        Extra[num34].Velocity = 4.0f;
                        Extra[num34].Mode = 27;
                    }
                    else if (++Texture[num35].frame > 38)
                    {
                        Texture[num35].frame = 27;
                    }
                    break;
                case 26:
                    num15 = Object[num34].TranslateX;
                    num17 = Object[num34].TranslateZ;
                    num23 = 1.0f / sqrt(num15 * num15 + num17 * num17);
                    num18 = fabs(num15 * num23);
                    num20 = fabs(num17 * num23);
                    num23 = num18;
                    num18 = num20;
                    num20 = num23;
                    if (num17 < 0.0f)
                    {
                        num18 = 0.0f - num18;
                    }
                    if (num15 > 0.0f)
                    {
                        num20 = 0.0f - num20;
                    }
                    Extra[num34].VectorX = num18;
                    Extra[num34].VectorZ = num20;
                    if (Texture[num35].frame == 47 && rand() > 28000)
                    {
                        Texture[num35].frame = 8;
                        Extra[num34].Velocity = 4.0f;
                        Extra[num34].Mode = 28;
                    }
                    else if (++Texture[num35].frame > 50)
                    {
                        Texture[num35].frame = 39;
                    }
                    break;
                case 27:
                    if (++Texture[num35].frame > 26)
                    {
                        Texture[num35].frame = 87;
                        Extra[num34].Mode = 17;
                    }
                    break;
                case 28:
                    if (++Texture[num35].frame > 13)
                    {
                        Texture[num35].frame = 87;
                        Extra[num34].Mode = 17;
                    }
                    break;
                case 29:
                    if (++Texture[num35].frame == 137)
                    {
                        Extra[num34].Count = 60;
                        Extra[num34].Mode = 30;
                    }
                    break;
                case 30:
                    if (--Extra[num34].Count == 15)
                    {
                        num18 = 0.0f - Object[num34].TranslateX;
                        num20 = 0.0f - Object[num34].TranslateZ;
                        num23 = 20.0f / sqrt(num18 * num18 + num20 * num20);
                        num18 *= num23;
                        num20 *= num23;
                        num15 = Object[num34].TranslateX + num18;
                        num16 = Object[num34].TranslateY + 80.0f;
                        num17 = Object[num34].TranslateZ + num20;
                        ExplodeF[flashfifo].Visible = 1;
                        ExplodeF[flashfifo].TranslateX = num15;
                        ExplodeF[flashfifo].TranslateY = num16;
                        ExplodeF[flashfifo].TranslateZ = num17;
                        ExplodeF[flashfifo].ScaleX = 0.3f;
                        ExplodeF[flashfifo].ScaleY = 0.3f;
                        Texture[33 + flashfifo].frame = 0;
                        if (++flashfifo > 15)
                        {
                            flashfifo = 8;
                        }
                        if (sound == 1)
                        {
                            IDirectSoundBuffer_Play(DSndBuf[36 + riflefifo], 0, 0, 0);
                            if (++riflefifo > 3)
                            {
                                riflefifo = 0;
                            }
                        }
                        if (rand() > 24000)
                        {
                            damage--;
                            if (sound == 1)
                            {
                                randomnumber = rand() >> 12;
                                switch (randomnumber)
                                {
                                case 0:
                                    IDirectSoundBuffer_Play(DSndBuf[28], 0, 0, 0);
                                    break;
                                case 1:
                                    IDirectSoundBuffer_Play(DSndBuf[28], 0, 0, 0);
                                    break;
                                case 2:
                                    IDirectSoundBuffer_Play(DSndBuf[29], 0, 0, 0);
                                    break;
                                case 3:
                                    IDirectSoundBuffer_Play(DSndBuf[29], 0, 0, 0);
                                    break;
                                case 4:
                                    IDirectSoundBuffer_Play(DSndBuf[30], 0, 0, 0);
                                    break;
                                case 5:
                                    IDirectSoundBuffer_Play(DSndBuf[31], 0, 0, 0);
                                    break;
                                case 6:
                                    IDirectSoundBuffer_Play(DSndBuf[32], 0, 0, 0);
                                    break;
                                case 7:
                                    IDirectSoundBuffer_Play(DSndBuf[33], 0, 0, 0);
                                    break;
                                }
                            }
                        }
                    }
                    if (Extra[num34].Count == 0)
                    {
                        Extra[num34].Mode = 31;
                    }
                    break;
                case 31:
                    if (--Texture[num35].frame < 125)
                    {
                        Texture[num35].frame = 87;
                        Extra[num34].Mode = 17;
                    }
                    break;
                case 32:
                    if (++Texture[num35].frame == 124)
                    {
                        Extra[num34].Count = 60;
                        Extra[num34].Mode = 33;
                    }
                    break;
                case 33:
                    if (--Extra[num34].Count == 15)
                    {
                        num18 = 0.0f - Object[num34].TranslateX;
                        num20 = 0.0f - Object[num34].TranslateZ;
                        num23 = 20.0f / sqrt(num18 * num18 + num20 * num20);
                        num18 *= num23;
                        num20 *= num23;
                        num15 = Object[num34].TranslateX + num18;
                        num16 = Object[num34].TranslateY + 100.0f;
                        num17 = Object[num34].TranslateZ + num20;
                        ExplodeF[flashfifo].Visible = 1;
                        ExplodeF[flashfifo].TranslateX = num15;
                        ExplodeF[flashfifo].TranslateY = num16;
                        ExplodeF[flashfifo].TranslateZ = num17;
                        ExplodeF[flashfifo].ScaleX = 0.3f;
                        ExplodeF[flashfifo].ScaleY = 0.3f;
                        Texture[33 + flashfifo].frame = 0;
                        if (++tracerfifo > 79)
                        {
                            tracerfifo = 0;
                        }
                        if (sound == 1)
                        {
                            IDirectSoundBuffer_Play(DSndBuf[36 + riflefifo], 0, 0, 0);
                            if (++riflefifo > 3)
                            {
                                riflefifo = 0;
                            }
                        }
                        if (rand() > 24000)
                        {
                            damage--;
                            if (sound == 1)
                            {
                                randomnumber = rand() >> 12;
                                switch (randomnumber)
                                {
                                case 0:
                                    IDirectSoundBuffer_Play(DSndBuf[28], 0, 0, 0);
                                    break;
                                case 1:
                                    IDirectSoundBuffer_Play(DSndBuf[28], 0, 0, 0);
                                    break;
                                case 2:
                                    IDirectSoundBuffer_Play(DSndBuf[29], 0, 0, 0);
                                    break;
                                case 3:
                                    IDirectSoundBuffer_Play(DSndBuf[29], 0, 0, 0);
                                    break;
                                case 4:
                                    IDirectSoundBuffer_Play(DSndBuf[30], 0, 0, 0);
                                    break;
                                case 5:
                                    IDirectSoundBuffer_Play(DSndBuf[31], 0, 0, 0);
                                    break;
                                case 6:
                                    IDirectSoundBuffer_Play(DSndBuf[32], 0, 0, 0);
                                    break;
                                case 7:
                                    IDirectSoundBuffer_Play(DSndBuf[33], 0, 0, 0);
                                    break;
                                }
                            }
                        }
                    }
                    if (Extra[num34].Count == 0)
                    {
                        Extra[num34].Mode = 34;
                    }
                    break;
                case 34:
                    if (--Texture[num35].frame < 118)
                    {
                        Texture[num35].frame = 87;
                        Extra[num34].Mode = 17;
                    }
                    break;
                case 35:
                    if (++Texture[num35].frame > 117)
                    {
                        Texture[num35].frame = 87;
                        Extra[num34].Mode = 17;
                    }
                    if (Texture[num35].frame == 107)
                    {
                        num15 = (rand() >> 6) - 256;
                        num16 = (rand() >> 5) + 1024;
                        num17 = (rand() >> 6) - 256;
                        num18 = num15 - Object[num34].TranslateX;
                        num19 = num16 - Object[num34].TranslateY;
                        num20 = num17 - Object[num34].TranslateZ;
                        num21 = 40.0f / sqrt(num18 * num18 + num19 * num19 + num20 * num20);
                        num18 *= num21;
                        num19 *= num21;
                        num20 *= num21;
                        Grenade[grenadefifo].Visible = 1;
                        Grenade[grenadefifo].TranslateX = Object[num34].TranslateX;
                        Grenade[grenadefifo].TranslateY = Object[num34].TranslateY + 120.0f;
                        Grenade[grenadefifo].TranslateZ = Object[num34].TranslateZ;
                        Grenade[grenadefifo].TranslateXInc = num18;
                        Grenade[grenadefifo].TranslateYInc = num19;
                        Grenade[grenadefifo].TranslateZInc = num20;
                        if (++grenadefifo > 7)
                        {
                            grenadefifo = 0;
                        }
                    }
                    break;
                case 36:
                    if (Texture[num35].frame == 88)
                    {
                        randomnumber = rand() >> 13;
                        Extra[num34].Velocity = 0.0f;
                        if (randomnumber == 0)
                        {
                            Texture[num35].frame = 125;
                            Extra[num34].Mode = 37;
                        }
                        if (randomnumber == 1 || randomnumber == 2)
                        {
                            Texture[num35].frame = 118;
                            Extra[num34].Mode = 39;
                        }
                        if (randomnumber == 3)
                        {
                            Texture[num35].frame = 93;
                            Extra[num34].Count = 90;
                            Extra[num34].Mode = 41;
                        }
                    }
                    if (Extra[num34].Mode == 36 && ++Texture[num35].frame > 92)
                    {
                        Texture[num35].frame = 79;
                    }
                    break;
                case 37:
                    if (++Texture[num35].frame == 137)
                    {
                        Extra[num34].Count = 60;
                        Extra[num34].Mode = 38;
                    }
                    break;
                case 38:
                    if (--Extra[num34].Count == 15)
                    {
                        num18 = 0.0f - Object[num34].TranslateX;
                        num20 = 0.0f - Object[num34].TranslateZ;
                        num23 = 20.0f / sqrt(num18 * num18 + num20 * num20);
                        num18 *= num23;
                        num20 *= num23;
                        num15 = Object[num34].TranslateX + num18;
                        num16 = Object[num34].TranslateY + 80.0f;
                        num17 = Object[num34].TranslateZ + num20;
                        ExplodeF[flashfifo].Visible = 1;
                        ExplodeF[flashfifo].TranslateX = num15;
                        ExplodeF[flashfifo].TranslateY = num16;
                        ExplodeF[flashfifo].TranslateZ = num17;
                        ExplodeF[flashfifo].ScaleX = 0.3f;
                        ExplodeF[flashfifo].ScaleY = 0.3f;
                        Texture[33 + flashfifo].frame = 0;
                        if (++flashfifo > 15)
                        {
                            flashfifo = 8;
                        }
                        if (sound == 1)
                        {
                            IDirectSoundBuffer_Play(DSndBuf[36 + riflefifo], 0, 0, 0);
                            if (++riflefifo > 3)
                            {
                                riflefifo = 0;
                            }
                        }
                        if (rand() > 24000)
                        {
                            damage--;
                            if (sound == 1)
                            {
                                randomnumber = rand() >> 12;
                                switch (randomnumber)
                                {
                                case 0:
                                    IDirectSoundBuffer_Play(DSndBuf[28], 0, 0, 0);
                                    break;
                                case 1:
                                    IDirectSoundBuffer_Play(DSndBuf[28], 0, 0, 0);
                                    break;
                                case 2:
                                    IDirectSoundBuffer_Play(DSndBuf[29], 0, 0, 0);
                                    break;
                                case 3:
                                    IDirectSoundBuffer_Play(DSndBuf[29], 0, 0, 0);
                                    break;
                                case 4:
                                    IDirectSoundBuffer_Play(DSndBuf[30], 0, 0, 0);
                                    break;
                                case 5:
                                    IDirectSoundBuffer_Play(DSndBuf[31], 0, 0, 0);
                                    break;
                                case 6:
                                    IDirectSoundBuffer_Play(DSndBuf[32], 0, 0, 0);
                                    break;
                                case 7:
                                    IDirectSoundBuffer_Play(DSndBuf[33], 0, 0, 0);
                                    break;
                                }
                            }
                        }
                    }
                    if (Extra[num34].Count == 0)
                    {
                        Extra[num34].Count = (rand() >> 10) + 30;
                    }
                    break;
                case 39:
                    if (++Texture[num35].frame == 124)
                    {
                        Extra[num34].Count = 60;
                        Extra[num34].Mode = 40;
                    }
                    break;
                case 40:
                    if (--Extra[num34].Count == 15)
                    {
                        num18 = 0.0f - Object[num34].TranslateX;
                        num20 = 0.0f - Object[num34].TranslateZ;
                        num23 = 20.0f / sqrt(num18 * num18 + num20 * num20);
                        num18 *= num23;
                        num20 *= num23;
                        num15 = Object[num34].TranslateX + num18;
                        num16 = Object[num34].TranslateY + 100.0f;
                        num17 = Object[num34].TranslateZ + num20;
                        ExplodeF[flashfifo].Visible = 1;
                        ExplodeF[flashfifo].TranslateX = num15;
                        ExplodeF[flashfifo].TranslateY = num16;
                        ExplodeF[flashfifo].TranslateZ = num17;
                        ExplodeF[flashfifo].ScaleX = 0.3f;
                        ExplodeF[flashfifo].ScaleY = 0.3f;
                        Texture[33 + flashfifo].frame = 0;
                        if (++flashfifo > 15)
                        {
                            flashfifo = 8;
                        }
                        if (sound == 1)
                        {
                            IDirectSoundBuffer_Play(DSndBuf[36 + riflefifo], 0, 0, 0);
                            if (++riflefifo > 3)
                            {
                                riflefifo = 0;
                            }
                        }
                        if (rand() > 24000)
                        {
                            damage--;
                            if (sound == 1)
                            {
                                randomnumber = rand() >> 12;
                                switch (randomnumber)
                                {
                                case 0:
                                    IDirectSoundBuffer_Play(DSndBuf[28], 0, 0, 0);
                                    break;
                                case 1:
                                    IDirectSoundBuffer_Play(DSndBuf[28], 0, 0, 0);
                                    break;
                                case 2:
                                    IDirectSoundBuffer_Play(DSndBuf[29], 0, 0, 0);
                                    break;
                                case 3:
                                    IDirectSoundBuffer_Play(DSndBuf[29], 0, 0, 0);
                                    break;
                                case 4:
                                    IDirectSoundBuffer_Play(DSndBuf[30], 0, 0, 0);
                                    break;
                                case 5:
                                    IDirectSoundBuffer_Play(DSndBuf[31], 0, 0, 0);
                                    break;
                                case 6:
                                    IDirectSoundBuffer_Play(DSndBuf[32], 0, 0, 0);
                                    break;
                                case 7:
                                    IDirectSoundBuffer_Play(DSndBuf[33], 0, 0, 0);
                                    break;
                                }
                            }
                        }
                    }
                    if (Extra[num34].Count == 0)
                    {
                        Extra[num34].Count = (rand() >> 10) + 30;
                    }
                    break;
                case 41:
                    if (--Extra[num34].Count > 0)
                    {
                        break;
                    }
                    if (++Texture[num35].frame > 117)
                    {
                        Texture[num35].frame = 93;
                        Extra[num34].Count = 90;
                    }
                    if (Texture[num35].frame == 107)
                    {
                        num15 = (rand() >> 6) - 256;
                        num16 = (rand() >> 5) + 1024;
                        num17 = (rand() >> 6) - 256;
                        num18 = num15 - Object[num34].TranslateX;
                        num19 = num16 - Object[num34].TranslateY;
                        num20 = num17 - Object[num34].TranslateZ;
                        num23 = rand() >> 11;
                        num21 = (20.0f + num23) / sqrt(num18 * num18 + num19 * num19 + num20 * num20);
                        num18 *= num21;
                        num19 *= num21;
                        num20 *= num21;
                        Grenade[grenadefifo].Visible = 1;
                        Grenade[grenadefifo].TranslateX = Object[num34].TranslateX;
                        Grenade[grenadefifo].TranslateY = Object[num34].TranslateY + 120.0f;
                        Grenade[grenadefifo].TranslateZ = Object[num34].TranslateZ;
                        Grenade[grenadefifo].TranslateXInc = num18;
                        Grenade[grenadefifo].TranslateYInc = num19;
                        Grenade[grenadefifo].TranslateZInc = num20;
                        if (++grenadefifo > 7)
                        {
                            grenadefifo = 0;
                        }
                    }
                    break;
                case 50:
                    Texture[num35].frame = 27;
                    Extra[num34].Velocity = 8.0f;
                    Extra[num34].Mode = 51;
                    Extra[num34].Count = (rand() >> 12) + 4;
                    break;
                case 51:
                    num15 = Object[num34].TranslateX;
                    num17 = Object[num34].TranslateZ;
                    num23 = 1.0f / sqrt(num15 * num15 + num17 * num17);
                    num18 = fabs(num15 * num23);
                    num20 = fabs(num17 * num23);
                    num23 = num18;
                    num18 = num20;
                    num20 = num23;
                    if (num17 > 0.0f)
                    {
                        num18 = 0.0f - num18;
                    }
                    if (num15 < 0.0f)
                    {
                        num20 = 0.0f - num20;
                    }
                    Extra[num34].VectorX = num18;
                    Extra[num34].VectorZ = num20;
                    if (++Texture[num35].frame == 38 && --Extra[num34].Count == 0)
                    {
                        Texture[num35].frame = 240;
                        Extra[num34].Velocity = 0.0f;
                        Extra[num34].Mode = 52;
                    }
                    if (Texture[num35].frame > 38 && Texture[num35].frame != 240)
                    {
                        Texture[num35].frame = 27;
                    }
                    break;
                case 52:
                    if (++Texture[num35].frame == 254)
                    {
                        percentage--;
                        Extra[num34].Mode = 59;
                    }
                    num37 = Extra[num34].Fire;
                    Fire[num37].TranslateY -= 4.65f;
                    break;
                case 53:
                    Texture[num35].frame = 39;
                    Extra[num34].Velocity = 8.0f;
                    Extra[num34].Mode = 54;
                    Extra[num34].Count = (rand() >> 12) + 6;
                    break;
                case 54:
                    num15 = Object[num34].TranslateX;
                    num17 = Object[num34].TranslateZ;
                    num23 = 1.0f / sqrt(num15 * num15 + num17 * num17);
                    num18 = fabs(num15 * num23);
                    num20 = fabs(num17 * num23);
                    num23 = num18;
                    num18 = num20;
                    num20 = num23;
                    if (num17 < 0.0f)
                    {
                        num18 = 0.0f - num18;
                    }
                    if (num15 > 0.0f)
                    {
                        num20 = 0.0f - num20;
                    }
                    Extra[num34].VectorX = num18;
                    Extra[num34].VectorZ = num20;
                    if (++Texture[num35].frame == 50 && --Extra[num34].Count == 0)
                    {
                        Texture[num35].frame = 255;
                        Extra[num34].Velocity = 0.0f;
                        Extra[num34].Mode = 55;
                    }
                    if (Texture[num35].frame > 50 && Texture[num35].frame != 255)
                    {
                        Texture[num35].frame = 39;
                    }
                    break;
                case 55:
                    if (++Texture[num35].frame == 269)
                    {
                        percentage--;
                        Extra[num34].Mode = 59;
                    }
                    num37 = Extra[num34].Fire;
                    Fire[num37].TranslateY -= 4.65f;
                    break;
                case 56:
                    Texture[num35].frame = (rand() >> 11) + 275;
                    Extra[num34].Velocity = 0.0f;
                    Extra[num34].Mode = 57;
                    Extra[num34].Count = (rand() >> 12) + 4;
                    break;
                case 57:
                    if (++Texture[num35].frame == 289 && --Extra[num34].Count == 0)
                    {
                        Extra[num34].Mode = 58;
                    }
                    if (Texture[num35].frame > 289)
                    {
                        Texture[num35].frame = 279;
                    }
                    break;
                case 58:
                    if (++Texture[num35].frame == 305)
                    {
                        percentage--;
                        Extra[num34].Mode = 59;
                    }
                    num37 = Extra[num34].Fire;
                    Fire[num37].TranslateY -= 4.375f;
                    break;
                case 59:
                    num37 = Extra[num34].Fire;
                    Fire[num37].ScaleY -= 0.01f;
                    if (Fire[num37].ScaleY < 0.02f)
                    {
                        Fire[num37].Visible = 0;
                        Extra[num34].Mode = 0;
                    }
                    break;
                case 60:
                    Extra[num34].Velocity = 0.0f;
                    num41 = Extra[num34].Mode2;
                    if (num41 == 23 || num41 == 25)
                    {
                        Extra[num34].Mode = 65;
                        Texture[num35].frame = 240;
                    }
                    if (num41 == 24 || num41 == 26)
                    {
                        Extra[num34].Mode = 66;
                        Texture[num35].frame = 255;
                    }
                    switch (num41)
                    {
                    case 30:
                    case 38:
                        Extra[num34].Mode = 64;
                        Texture[num35].frame = 207;
                        break;
                    default:
                        randomnumber = rand() >> 13;
                        if (randomnumber < 2)
                        {
                            Extra[num34].Mode = 61;
                            Texture[num35].frame = 162;
                        }
                        if (randomnumber == 2)
                        {
                            Extra[num34].Mode = 62;
                            Texture[num35].frame = 177;
                        }
                        if (randomnumber > 2)
                        {
                            Extra[num34].Mode = 63;
                            Texture[num35].frame = 192;
                        }
                        break;
                    case 23:
                    case 24:
                    case 25:
                    case 26:
                        break;
                    }
                    break;
                case 61:
                    if (++Texture[num35].frame == 176)
                    {
                        Extra[num34].Mode = 0;
                    }
                    break;
                case 62:
                    if (++Texture[num35].frame == 191)
                    {
                        Extra[num34].Mode = 0;
                    }
                    break;
                case 63:
                    if (++Texture[num35].frame == 206)
                    {
                        Extra[num34].Mode = 0;
                    }
                    break;
                case 64:
                    if (++Texture[num35].frame == 221)
                    {
                        Extra[num34].Mode = 0;
                    }
                    break;
                case 65:
                    if (++Texture[num35].frame == 254)
                    {
                        Extra[num34].Mode = 0;
                    }
                    break;
                case 66:
                    if (++Texture[num35].frame == 269)
                    {
                        Extra[num34].Mode = 0;
                    }
                    break;
                case 70:
                    if (++Texture[num35].frame > 145)
                    {
                        Texture[num35].frame = 145;
                    }
                    break;
                case 71:
                    if (++Texture[num35].frame > 153)
                    {
                        Texture[num35].frame = 153;
                    }
                    break;
                case 72:
                    if (++Texture[num35].frame > 161)
                    {
                        Texture[num35].frame = 161;
                    }
                    break;
                case 73:
                    if (++Texture[num35].frame > 229)
                    {
                        Texture[num35].frame = 229;
                    }
                    break;
                case 74:
                    if (++Texture[num35].frame > 274)
                    {
                        Texture[num35].frame = 274;
                    }
                    break;
                }
                if (Extra[num34].Mode > 1 && Extra[num34].Mode < 70)
                {
                    Object[num34].TranslateX += Extra[num34].VectorX * Extra[num34].Velocity;
                    Object[num34].TranslateZ += Extra[num34].VectorZ * Extra[num34].Velocity;
                    Object[num34].RotateY = cameray;
                    if (Extra[num34].Mode >= 17)
                    {
                        hmapx = (int)((Object[num34].TranslateX + 15000.0f) * 0.05f);
                        hmapz = (int)((Object[num34].TranslateZ + 15000.0f) * 0.05f);
                        hdata = H(hmapx + hmapz * 1501);
                        Object[num34].TranslateY = (float)hdata * 8.0f;
                    }
                    if (Extra[num34].Mode >= 50 && Extra[num34].Mode <= 59)
                    {
                        num37 = Extra[num34].Fire;
                        if (Object[num34].TranslateX >= 0.0f)
                        {
                            Fire[num37].TranslateX = Object[num34].TranslateX - 5.0f;
                        }
                        else
                        {
                            Fire[num37].TranslateX = Object[num34].TranslateX + 5.0f;
                        }
                        if (Object[num34].TranslateZ >= 0.0f)
                        {
                            Fire[num37].TranslateZ = Object[num34].TranslateZ - 5.0f;
                        }
                        else
                        {
                            Fire[num37].TranslateZ = Object[num34].TranslateZ + 5.0f;
                        }
                        num36 = Extra[num34].Mode;
                        if (num36 != 52 && num36 != 55 && num36 != 58 && num36 != 59)
                        {
                            Fire[num37].TranslateY = Object[num34].TranslateY + 60.0f;
                        }
                    }
                }
                if (Extra[num34].Mode >= 70)
                {
                    if (Object[num34].TranslateY < 0.0f)
                    {
                        Object[num34].Visible = 0;
                    }
                    else
                    {
                        Extra[num34].TranslateX *= 0.98f;
                        Extra[num34].TranslateZ *= 0.98f;
                        Extra[num34].TranslateY -= 2.0f;
                        Object[num34].TranslateX += Extra[num34].TranslateX;
                        Object[num34].TranslateY += Extra[num34].TranslateY;
                        Object[num34].TranslateZ += Extra[num34].TranslateZ;
                    }
                }
            }
            num35++;
        }
        for (num34 = 37; num34 <= 84; num34++)
        {
            if (num34 == 49)
            {
                num34 = 73;
            }
            if (Object[num34].Visible == 1)
            {
                num23 = Object[num34].RotateY * (3.14159265f / 180.0f);
                num7 = sin(num23);
                num8 = cos(num23);
                num24 = 100.0f * num8 + -150.0f * num7 + Object[num34].TranslateX;
                num25 = -150.0f * num8 - 100.0f * num7 + Object[num34].TranslateZ;
                num26 = -100.0f * num8 + -150.0f * num7 + Object[num34].TranslateX;
                num27 = -150.0f * num8 - -100.0f * num7 + Object[num34].TranslateZ;
                num28 = -100.0f * num8 + 150.0f * num7 + Object[num34].TranslateX;
                num29 = 150.0f * num8 - -100.0f * num7 + Object[num34].TranslateZ;
                num30 = 100.0f * num8 + 150.0f * num7 + Object[num34].TranslateX;
                num31 = 150.0f * num8 - 100.0f * num7 + Object[num34].TranslateZ;
                hmapx = (int)floor((num24 + 15000.0f) * 0.05f);
                hmapz = (int)floor((num25 + 15000.0f) * 0.05f);
                hptr = hmapx + hmapz * 1501;
                hdata = H(hptr);
                num9 = hdata;
                hdata = H(hptr + 1);
                num10 = hdata;
                hdata = H(hptr + 1501);
                num11 = hdata;
                hdata = H(hptr + 1501 + 1);
                num12 = hdata;
                num23 = hmapx;
                num13 = (num24 + 15000.0f) * 0.05f - num23;
                num14 = 1.0f - num13;
                num9 = num9 * num14 + num10 * num13;
                num11 = num11 * num14 + num12 * num13;
                num23 = hmapz;
                num13 = (num25 + 15000.0f) * 0.05f - num23;
                num14 = 1.0f - num13;
                float num44 = (num9 * num14 + num11 * num13) * 8.0f;
                hmapx = (int)floor((num26 + 15000.0f) * 0.05f);
                hmapz = (int)floor((num27 + 15000.0f) * 0.05f);
                hptr = hmapx + hmapz * 1501;
                hdata = H(hptr);
                num9 = hdata;
                hdata = H(hptr + 1);
                num10 = hdata;
                hdata = H(hptr + 1501);
                num11 = hdata;
                hdata = H(hptr + 1501 + 1);
                num12 = hdata;
                num23 = hmapx;
                num13 = (num26 + 15000.0f) * 0.05f - num23;
                num14 = 1.0f - num13;
                num9 = num9 * num14 + num10 * num13;
                num11 = num11 * num14 + num12 * num13;
                num23 = hmapz;
                num13 = (num27 + 15000.0f) * 0.05f - num23;
                num14 = 1.0f - num13;
                num = (num9 * num14 + num11 * num13) * 8.0f;
                hmapx = (int)floor((num28 + 15000.0f) * 0.05f);
                hmapz = (int)floor((num29 + 15000.0f) * 0.05f);
                hptr = hmapx + hmapz * 1501;
                hdata = H(hptr);
                num9 = hdata;
                hdata = H(hptr + 1);
                num10 = hdata;
                hdata = H(hptr + 1501);
                num11 = hdata;
                hdata = H(hptr + 1501 + 1);
                num12 = hdata;
                num23 = hmapx;
                num13 = (num28 + 15000.0f) * 0.05f - num23;
                num14 = 1.0f - num13;
                num9 = num9 * num14 + num10 * num13;
                num11 = num11 * num14 + num12 * num13;
                num23 = hmapz;
                num13 = (num29 + 15000.0f) * 0.05f - num23;
                num14 = 1.0f - num13;
                num2 = (num9 * num14 + num11 * num13) * 8.0f;
                hmapx = (int)floor((num30 + 15000.0f) * 0.05f);
                hmapz = (int)floor((num31 + 15000.0f) * 0.05f);
                hptr = hmapx + hmapz * 1501;
                hdata = H(hptr);
                num9 = hdata;
                hdata = H(hptr + 1);
                num10 = hdata;
                hdata = H(hptr + 1501);
                num11 = hdata;
                hdata = H(hptr + 1501 + 1);
                num12 = hdata;
                num23 = hmapx;
                num13 = (num30 + 15000.0f) * 0.05f - num23;
                num14 = 1.0f - num13;
                num9 = num9 * num14 + num10 * num13;
                num11 = num11 * num14 + num12 * num13;
                num23 = hmapz;
                num13 = (num31 + 15000.0f) * 0.05f - num23;
                num14 = 1.0f - num13;
                num3 = (num9 * num14 + num11 * num13) * 8.0f;
                resetobjectmatrix(num34);
                num4 = (num44 + num) * 0.5f;
                num5 = (num3 + num2) * 0.5f;
                hmapy = num4 - num5;
                num6 = 300.0f;
                num23 = sqrt(num6 * num6 + hmapy * hmapy);
                num6 /= num23;
                Extra[num34].VectorY = hmapy / num23;
                Object[num34].RotateX = acos(num6) * 57.29578f;
                if (num4 < num5)
                {
                    Object[num34].RotateX *= -1.0f;
                }
                num5 = (num + num2) * 0.5f;
                num4 = (num44 + num3) * 0.5f;
                hmapy = num4 - num5;
                num6 = 200.0f;
                hmapy = sqrt(num6 * num6 + hmapy * hmapy);
                num6 /= hmapy;
                Object[num34].RotateZ = acos(num6) * 57.29578f;
                if (num4 < num5)
                {
                    Object[num34].RotateZ *= -1.0f;
                }
                rotatez(num34);
                rotatex(num34);
                rotatey(num34);
                Object[num34].TranslateY = (num4 + num5) * 0.5f;
                Object[num34].Mat10 = Object[num34].TranslateX;
                Object[num34].Mat11 = Object[num34].TranslateY;
                Object[num34].Mat12 = Object[num34].TranslateZ;
            }
        }
        num35 = 37;
        for (num34 = 250; num34 <= 293; num34++)
        {
            if (num34 == 262)
            {
                num35 = 73;
            }
            if (num34 == 274)
            {
                num35 = 142;
            }
            if (num34 == 286)
            {
                num35 = 178;
            }
            Object[num34].Visible = 0;
            if (Object[num35].Visible == 1 && fabs(Object[num35].TranslateX) < 14000.0f && fabs(Object[num35].TranslateZ) < 14000.0f)
            {
                Object[num34].Visible = 1;
                Object[num34].RotateY = Object[num35].RotateY;
                Object[num34].TranslateX = Object[num35].TranslateX;
                Object[num34].TranslateY = 0.0f;
                Object[num34].TranslateZ = Object[num35].TranslateZ;
                Object[num34].Mat10 = Object[num34].TranslateX;
                Object[num34].Mat11 = Object[num34].TranslateY;
                Object[num34].Mat12 = Object[num34].TranslateZ;
                resetobjectmatrix(num34);
                rotatey(num34);
                for (num42 = Object[num34].DataPtr; mem[num42].i != 1; num42 += num39)
                {
                    num38 = mem[num42].i & 0xFF;
                    num39 = mem[num42].i & 0xFF00;
                    num39 >>= 8;
                    if (num38 != 0)
                    {
                        num22 = num42 + 1;
                        for (num36 = 0; num36 < num38; num36++)
                        {
                            num18 = mem[num22].f;
                            num20 = mem[num22 + 2].f;
                            num15 = num18 * Object[num34].Mat1 + num20 * Object[num34].Mat7 + Object[num34].Mat10;
                            num17 = num18 * Object[num34].Mat3 + num20 * Object[num34].Mat9 + Object[num34].Mat12;
                            hmapx = (int)((num15 + 15000.0f) * 0.05f);
                            hmapz = (int)((num17 + 15000.0f) * 0.05f);
                            hdata = H(hmapx + hmapz * 1501);
                            num23 = hdata * 8;
                            mem[num22 + 1].f = num23 + 12.0f;
                            num22 += 3;
                        }
                    }
                    if (num39 == 0)
                    {
                        break;
                    }
                }
                num42++;
            }
            num35++;
        }
    }

void Bh2Engine::WeaponsManager()
    {
        float num = 0.0f;
        float num2 = 0.0f;
        float num3 = 0.0f;
        float num4 = 0.0f;
        float num5 = 0.0f;
        float num6 = 0.0f;
        float num7 = 0.0f;
        float num8 = 0.0f;
        float num9 = 0.0f;
        float num10 = 0.0f;
        float num11 = 0.0f;
        float num12 = 0.0f;
        float num13 = 0.0f;
        float num14 = 0.0f;
        float num15 = 0.0f;
        float num16 = 0.0f;
        float num17 = 0.0f;
        float num18 = 0.0f;
        int num19 = 0;
        int num20 = 0;
        int num21 = 0;
        int num22 = 0;
        int num23 = 0;
        int num24 = 0;
        int num25 = 0;
        int num26 = 0;
        for (num19 = 21; num19 <= 22; num19++)
        {
            if (Extra[num19].Count >= 5 && Extra[num19].Count <= 6)
            {
                Object[num19].TranslateZ += 30.0f;
            }
            if (Extra[num19].Count >= 1 && Extra[num19].Count <= 4)
            {
                Object[num19].TranslateZ -= 15.0f;
            }
            if (--Extra[num19].Count <= 0)
            {
                Extra[num19].Count = 0;
            }
        }
        if (Extra[24].Count >= 7)
        {
            Object[24].TranslateZ += 36.0f;
        }
        if (Extra[24].Count >= 1 && Extra[24].Count <= 6)
        {
            Object[24].TranslateZ -= 12.0f;
        }
        if (--Extra[24].Count <= 0)
        {
            Extra[24].Count = 0;
        }
        if (Extra[26].Count == 4)
        {
            Object[26].RotateX = 2.0f;
            Object[27].TranslateZ = 8.0f;
        }
        if (Extra[26].Count == 3)
        {
            Object[26].RotateX = 3.0f;
            Object[27].TranslateZ = 12.0f;
        }
        if (Extra[26].Count == 2)
        {
            Object[26].RotateX = 2.0f;
            Object[27].TranslateZ = 8.0f;
        }
        if (Extra[26].Count == 1)
        {
            Object[26].RotateX = 0.0f;
            Object[27].TranslateZ = 0.0f;
        }
        if (--Extra[26].Count <= 0)
        {
            Extra[26].Count = 0;
        }
        if (Extra[25].Count > 0)
        {
            Object[25].RotateZ -= 30.0f;
        }
        if (--Extra[25].Count <= 0)
        {
            Extra[25].Count = 0;
        }
        for (num19 = 0; num19 < 80; num19++)
        {
            if (Tracer[num19].Visible != 1)
            {
                continue;
            }
            num13 = Tracer[num19].TranslateX;
            num14 = Tracer[num19].TranslateY;
            num15 = Tracer[num19].TranslateZ;
            num3 = num13 + Tracer[num19].TranslateXInc;
            num4 = num14 + Tracer[num19].TranslateYInc;
            num5 = num15 + Tracer[num19].TranslateZInc;
            Tracer[num19].TranslateX = num3;
            Tracer[num19].TranslateY = num4;
            Tracer[num19].TranslateZ = num5;
            num7 = Tracer[num19].TranslateXInc * 0.002f;
            num8 = Tracer[num19].TranslateYInc * 0.002f;
            num9 = Tracer[num19].TranslateZInc * 0.002f;
            Tracer[num19].TranslateYInc -= 0.16f;
            if (num3 < -25000.0f || num3 > 25000.0f || num5 < -25000.0f || num5 > 25000.0f || num4 > 10000.0f)
            {
                Tracer[num19].Visible = 0;
            }
            else if (fabs(num3) >= 15000.0f || fabs(num5) >= 15000.0f)
            {
                if (num4 < 0.0f)
                {
                    Tracer[num19].Visible = 0;
                }
            }
            else
            {
                hmapx = (int)((num3 + 15000.0f) * 0.05f);
                hmapz = (int)((num5 + 15000.0f) * 0.05f);
                hdata = H(hmapx + hmapz * 1501);
                num17 = (float)hdata * 8.0f;
                if (num4 < num17)
                {
                    Tracer[num19].Visible = 0;
                    DirtHit[dirtfifo].Visible = 1;
                    DirtHit[dirtfifo].TranslateX = num3;
                    DirtHit[dirtfifo].TranslateY = num17;
                    DirtHit[dirtfifo].TranslateZ = num5;
                    DirtHit[dirtfifo].Shade = 0.5f;
                    if (daytime == 0)
                    {
                        DirtHit[dirtfifo].Shade = 0.25f;
                    }
                    Texture[219 + dirtfifo].frame = 0;
                    if (++dirtfifo > 7)
                    {
                        dirtfifo = 0;
                    }
                }
            }
            for (num20 = 178; num20 <= 185; num20++)
            {
                if (Object[num20].Visible != 1)
                {
                    continue;
                }
                num10 = Object[num20].TranslateX - num3;
                num11 = Object[num20].TranslateY - num4;
                num12 = Object[num20].TranslateZ - num5;
                num6 = sqrt(num10 * num10 + num11 * num11 + num12 * num12);
                if (!(num6 < 900.0f))
                {
                    continue;
                }
                resetobjectmatrix(num20);
                if (Object[num20].RotateZ != 0.0f)
                {
                    rotatez(num20);
                }
                if (Object[num20].RotateX != 0.0f)
                {
                    rotatex(num20);
                }
                if (Object[num20].RotateY != 0.0f)
                {
                    rotatey(num20);
                }
                Object[num20].Mat10 = Object[num20].TranslateX;
                Object[num20].Mat11 = Object[num20].TranslateY;
                Object[num20].Mat12 = Object[num20].TranslateZ;
                num22 = Intersection(num20, 5, num13, num14, num15, num7, num8, num9, 500.0f);
                if (num22 < 0)
                {
                    continue;
                }
                Tracer[num19].Visible = 0;
                ExplodeF[explodeffifo].Visible = 1;
                ExplodeF[explodeffifo].TranslateX = num13;
                ExplodeF[explodeffifo].TranslateY = num14;
                ExplodeF[explodeffifo].TranslateZ = num15;
                ExplodeF[explodeffifo].ScaleX = 1.0f;
                ExplodeF[explodeffifo].ScaleY = 1.0f;
                Texture[33 + explodeffifo].frame = 0;
                if (++explodeffifo > 7)
                {
                    explodeffifo = 0;
                }
                if (num22 == 2 && Extra[num20].Alive > 0 && --Extra[num20].Alive <= 0)
                {
                    if (Extra[num20].Mode <= 7)
                    {
                        percentage -= 6.0f;
                    }
                    Extra[num20].Mode = 13;
                }
                if (num22 == 1 && Extra[num20].Alive > 0)
                {
                    Extra[num20].Alive -= 2;
                    if (Extra[num20].Alive <= 0)
                    {
                        if (Extra[num20].Mode <= 7)
                        {
                            percentage -= 6.0f;
                        }
                        Extra[num20].Mode = 13;
                    }
                }
                if (num22 == 0)
                {
                    Extra[num20].Alive = 0;
                    Object[num20].Visible = 0;
                    Object[num20 + 8].Visible = 0;
                    Object[num20 + 16].Visible = 0;
                    Object[num20 + 24].Visible = 0;
                    ExplodeObjectAir(num20, 40, Object[num20].TranslateX, Object[num20].TranslateY, Object[num20].TranslateZ);
                    if (Extra[num20].Mode <= 7)
                    {
                        percentage -= 6.0f;
                    }
                    if (Extra[num20].Mode == 7 || Extra[num20].Mode == 8)
                    {
                        craash = num20;
                    }
                }
            }
            for (num20 = 294; num20 <= 357; num20++)
            {
                if (Object[num20].Visible != 1)
                {
                    continue;
                }
                num10 = Object[num20].TranslateX - num3;
                num11 = Object[num20].TranslateY - num4;
                num12 = Object[num20].TranslateZ - num5;
                num6 = sqrt(num10 * num10 + num11 * num11 + num12 * num12);
                if (!(num6 < 700.0f))
                {
                    continue;
                }
                resetobjectmatrix(num20);
                if (Object[num20].RotateZ != 0.0f)
                {
                    rotatez(num20);
                }
                if (Object[num20].RotateX != 0.0f)
                {
                    rotatex(num20);
                }
                if (Object[num20].RotateY != 0.0f)
                {
                    rotatey(num20);
                }
                Object[num20].Mat10 = Object[num20].TranslateX;
                Object[num20].Mat11 = Object[num20].TranslateY;
                Object[num20].Mat12 = Object[num20].TranslateZ;
                num22 = Intersection(num20, 7, num13, num14, num15, num7, num8, num9, 500.0f);
                if (num22 < 0)
                {
                    continue;
                }
                Tracer[num19].Visible = 0;
                Object[num20].Visible = 0;
                num24 = Object[num20].Child;
                Object[num24].Visible = 0;
                if (num24 >= 454 && num24 < 458)
                {
                    damage += 15;
                    framedelay = 150;
                    if (sound == 1)
                    {
                        IDirectSoundBuffer_Play(DSndBuf[27], 0, 0, 0);
                    }
                }
                if (num24 >= 458 && num24 < 462)
                {
                    bullets += 50;
                    framedelay = 150;
                    if (sound == 1)
                    {
                        IDirectSoundBuffer_Play(DSndBuf[27], 0, 0, 0);
                    }
                }
                if (num24 >= 462 && num24 < 466)
                {
                    rounds += 4;
                    framedelay = 150;
                    if (sound == 1)
                    {
                        IDirectSoundBuffer_Play(DSndBuf[27], 0, 0, 0);
                    }
                }
                if (num24 >= 466 && num24 < 469)
                {
                    missiles += 2;
                    framedelay = 150;
                    if (sound == 1)
                    {
                        IDirectSoundBuffer_Play(DSndBuf[27], 0, 0, 0);
                    }
                }
                if (num24 >= 358 && num24 <= 453)
                {
                    percentage--;
                    Blood[bloodfifo].Visible = 1;
                    Blood[bloodfifo].TranslateX = num13;
                    Blood[bloodfifo].TranslateY = num14;
                    Blood[bloodfifo].TranslateZ = num15;
                    Texture[227 + bloodfifo].frame = 0;
                    if (++bloodfifo > 3)
                    {
                        bloodfifo = 0;
                    }
                    continue;
                }
                ExplodeF[explodeffifo].Visible = 1;
                ExplodeF[explodeffifo].TranslateX = num13;
                ExplodeF[explodeffifo].TranslateY = num14;
                ExplodeF[explodeffifo].TranslateZ = num15;
                ExplodeF[explodeffifo].ScaleX = 4.0f;
                ExplodeF[explodeffifo].ScaleY = 4.0f;
                Texture[33 + explodeffifo].frame = 0;
                if (++explodeffifo > 7)
                {
                    explodeffifo = 0;
                }
            }
            num11 = num4 - 800.0f;
            num6 = sqrt(num3 * num3 + num11 * num11 + num5 * num5);
            if (num6 < 300.0f)
            {
                Tracer[num19].Visible = 0;
                damage--;
                if (sound == 1)
                {
                    randomnumber = rand() >> 12;
                    switch (randomnumber)
                    {
                    case 0:
                        IDirectSoundBuffer_Play(DSndBuf[28], 0, 0, 0);
                        break;
                    case 1:
                        IDirectSoundBuffer_Play(DSndBuf[28], 0, 0, 0);
                        break;
                    case 2:
                        IDirectSoundBuffer_Play(DSndBuf[29], 0, 0, 0);
                        break;
                    case 3:
                        IDirectSoundBuffer_Play(DSndBuf[29], 0, 0, 0);
                        break;
                    case 4:
                        IDirectSoundBuffer_Play(DSndBuf[30], 0, 0, 0);
                        break;
                    case 5:
                        IDirectSoundBuffer_Play(DSndBuf[31], 0, 0, 0);
                        break;
                    case 6:
                        IDirectSoundBuffer_Play(DSndBuf[32], 0, 0, 0);
                        break;
                    case 7:
                        IDirectSoundBuffer_Play(DSndBuf[33], 0, 0, 0);
                        break;
                    }
                }
            }
            if (num4 < 750.0f)
            {
                num22 = IntersectSoldiers(num13, num14, num15, num7, num8, num9, 500.0f);
                if (num22 != -1)
                {
                    Tracer[num19].Visible = 0;
                    if (Extra[num22].Mode >= 2 && Extra[num22].Mode <= 41)
                    {
                        Extra[num22].Mode2 = Extra[num22].Mode;
                        Extra[num22].Mode = 60;
                        percentage--;
                        Blood[bloodfifo].Visible = 1;
                        Blood[bloodfifo].TranslateX = num13;
                        Blood[bloodfifo].TranslateY = num14;
                        Blood[bloodfifo].TranslateZ = num15;
                        Texture[227 + bloodfifo].frame = 0;
                        if (++bloodfifo > 3)
                        {
                            bloodfifo = 0;
                        }
                        if (sound == 1)
                        {
                            randomnumber = rand() >> 12;
                            switch (randomnumber)
                            {
                            case 0:
                                IDirectSoundBuffer_Play(DSndBuf[63], 0, 0, 0);
                                break;
                            case 2:
                                IDirectSoundBuffer_Play(DSndBuf[64], 0, 0, 0);
                                break;
                            case 4:
                                IDirectSoundBuffer_Play(DSndBuf[65], 0, 0, 0);
                                break;
                            case 6:
                                IDirectSoundBuffer_Play(DSndBuf[66], 0, 0, 0);
                                break;
                            }
                        }
                    }
                }
                for (num20 = 37; num20 <= 48; num20++)
                {
                    if (Object[num20].Visible != 1)
                    {
                        continue;
                    }
                    num10 = Object[num20].TranslateX - num3;
                    num11 = Object[num20].TranslateY - num4;
                    num12 = Object[num20].TranslateZ - num5;
                    num6 = sqrt(num10 * num10 + num11 * num11 + num12 * num12);
                    if (!(num6 < 500.0f))
                    {
                        continue;
                    }
                    resetobjectmatrix(num20);
                    num22 = Intersection(num20, 0, num13, num14, num15, num7, num8, num9, 500.0f);
                    if (num22 >= 0)
                    {
                        Tracer[num19].Visible = 0;
                        ExplodeF[explodeffifo].Visible = 1;
                        ExplodeF[explodeffifo].TranslateX = num13;
                        ExplodeF[explodeffifo].TranslateY = num14;
                        ExplodeF[explodeffifo].TranslateZ = num15;
                        ExplodeF[explodeffifo].ScaleX = 1.0f;
                        ExplodeF[explodeffifo].ScaleY = 1.0f;
                        Texture[33 + explodeffifo].frame = 0;
                        if (++explodeffifo > 7)
                        {
                            explodeffifo = 0;
                        }
                    }
                }
                for (num20 = 73; num20 <= 84; num20++)
                {
                    if (Object[num20].Visible != 1)
                    {
                        continue;
                    }
                    num10 = Object[num20].TranslateX - num3;
                    num11 = Object[num20].TranslateY - num4;
                    num12 = Object[num20].TranslateZ - num5;
                    num6 = sqrt(num10 * num10 + num11 * num11 + num12 * num12);
                    if (!(num6 < 500.0f))
                    {
                        continue;
                    }
                    resetobjectmatrix(num20);
                    num22 = Intersection(num20, 1, num13, num14, num15, num7, num8, num9, 500.0f);
                    if (num22 >= 0)
                    {
                        Tracer[num19].Visible = 0;
                        ExplodeF[explodeffifo].Visible = 1;
                        ExplodeF[explodeffifo].TranslateX = num13;
                        ExplodeF[explodeffifo].TranslateY = num14;
                        ExplodeF[explodeffifo].TranslateZ = num15;
                        ExplodeF[explodeffifo].ScaleX = 1.0f;
                        ExplodeF[explodeffifo].ScaleY = 1.0f;
                        Texture[33 + explodeffifo].frame = 0;
                        if (++explodeffifo > 7)
                        {
                            explodeffifo = 0;
                        }
                    }
                }
                continue;
            }
            for (num20 = 117; num20 <= 132; num20++)
            {
                if (Object[num20].Visible != 1)
                {
                    continue;
                }
                num10 = Object[num20].TranslateX - num3;
                num11 = Object[num20].TranslateY - num4;
                num12 = Object[num20].TranslateZ - num5;
                num6 = sqrt(num10 * num10 + num11 * num11 + num12 * num12);
                if (!(num6 < 670.0f))
                {
                    continue;
                }
                resetobjectmatrix(num20);
                if (Object[num20].RotateZ != 0.0f)
                {
                    rotatez(num20);
                }
                if (Object[num20].RotateX != 0.0f)
                {
                    rotatex(num20);
                }
                if (Object[num20].RotateY != 0.0f)
                {
                    rotatey(num20);
                }
                Object[num20].Mat10 = Object[num20].TranslateX;
                Object[num20].Mat11 = Object[num20].TranslateY;
                Object[num20].Mat12 = Object[num20].TranslateZ;
                num22 = Intersection(num20, 2, num13, num14, num15, num7, num8, num9, 500.0f);
                if (num22 < 0)
                {
                    continue;
                }
                Tracer[num19].Visible = 0;
                ExplodeF[explodeffifo].Visible = 1;
                ExplodeF[explodeffifo].TranslateX = num13;
                ExplodeF[explodeffifo].TranslateY = num14;
                ExplodeF[explodeffifo].TranslateZ = num15;
                ExplodeF[explodeffifo].ScaleX = 2.5f;
                ExplodeF[explodeffifo].ScaleY = 2.5f;
                Texture[33 + explodeffifo].frame = 0;
                if (++explodeffifo > 7)
                {
                    explodeffifo = 0;
                }
                if (num22 == 2 && Extra[num20].Alive > 0 && --Extra[num20].Alive <= 0)
                {
                    Extra[num20].Mode = 15;
                }
                if (num22 == 1 && Extra[num20].Alive > 0)
                {
                    Extra[num20].Alive -= 2;
                    if (Extra[num20].Alive <= 0)
                    {
                        Extra[num20].Mode = 15;
                    }
                }
                if (num22 != 0)
                {
                    continue;
                }
                Object[num20].Visible = 0;
                ExplodeObjectAir(num20, 40, Object[num20].TranslateX, Object[num20].TranslateY, Object[num20].TranslateZ);
                percentage -= 10.0f;
                if (sound == 1)
                {
                    IDirectSoundBuffer_Play(DSndBuf[50 + exffifo], 0, 0, 0);
                    if (++exffifo > 3)
                    {
                        exffifo = 0;
                    }
                }
            }
            for (num20 = 133; num20 <= 141; num20++)
            {
                if (Object[num20].Visible != 1)
                {
                    continue;
                }
                num10 = Object[num20].TranslateX - num3;
                num11 = Object[num20].TranslateY - num4;
                num12 = Object[num20].TranslateZ - num5;
                num6 = sqrt(num10 * num10 + num11 * num11 + num12 * num12);
                if (!(num6 < 1100.0f))
                {
                    continue;
                }
                resetobjectmatrix(num20);
                if (Object[num20].RotateZ != 0.0f)
                {
                    rotatez(num20);
                }
                if (Object[num20].RotateX != 0.0f)
                {
                    rotatex(num20);
                }
                if (Object[num20].RotateY != 0.0f)
                {
                    rotatey(num20);
                }
                Object[num20].Mat10 = Object[num20].TranslateX;
                Object[num20].Mat11 = Object[num20].TranslateY;
                Object[num20].Mat12 = Object[num20].TranslateZ;
                num22 = Intersection(num20, 3, num13, num14, num15, num7, num8, num9, 500.0f);
                if (num22 < 0)
                {
                    continue;
                }
                Tracer[num19].Visible = 0;
                ExplodeF[explodeffifo].Visible = 1;
                ExplodeF[explodeffifo].TranslateX = num13;
                ExplodeF[explodeffifo].TranslateY = num14;
                ExplodeF[explodeffifo].TranslateZ = num15;
                ExplodeF[explodeffifo].ScaleX = 2.5f;
                ExplodeF[explodeffifo].ScaleY = 2.5f;
                Texture[33 + explodeffifo].frame = 0;
                if (++explodeffifo > 7)
                {
                    explodeffifo = 0;
                }
                Extra[num20].Mode = 0;
                ExplodeObjectAir(num20, 40, Object[num20].TranslateX, Object[num20].TranslateY, Object[num20].TranslateZ);
                if (sound == 1)
                {
                    IDirectSoundBuffer_Play(DSndBuf[50 + exffifo], 0, 0, 0);
                    if (++exffifo > 3)
                    {
                        exffifo = 0;
                    }
                }
            }
            for (num20 = 142; num20 <= 153; num20++)
            {
                if (Object[num20].Visible != 1)
                {
                    continue;
                }
                num10 = Object[num20].TranslateX - num3;
                num11 = Object[num20].TranslateY - num4;
                num12 = Object[num20].TranslateZ - num5;
                num6 = sqrt(num10 * num10 + num11 * num11 + num12 * num12);
                if (!(num6 < 590.0f))
                {
                    continue;
                }
                resetobjectmatrix(num20);
                if (Object[num20].RotateZ != 0.0f)
                {
                    rotatez(num20);
                }
                if (Object[num20].RotateX != 0.0f)
                {
                    rotatex(num20);
                }
                if (Object[num20].RotateY != 0.0f)
                {
                    rotatey(num20);
                }
                Object[num20].Mat10 = Object[num20].TranslateX;
                Object[num20].Mat11 = Object[num20].TranslateY;
                Object[num20].Mat12 = Object[num20].TranslateZ;
                num22 = Intersection(num20, 4, num13, num14, num15, num7, num8, num9, 500.0f);
                if (num22 < 0)
                {
                    continue;
                }
                Tracer[num19].Visible = 0;
                ExplodeF[explodeffifo].Visible = 1;
                ExplodeF[explodeffifo].TranslateX = num13;
                ExplodeF[explodeffifo].TranslateY = num14;
                ExplodeF[explodeffifo].TranslateZ = num15;
                ExplodeF[explodeffifo].ScaleX = 1.0f;
                ExplodeF[explodeffifo].ScaleY = 1.0f;
                Texture[33 + explodeffifo].frame = 0;
                if (++explodeffifo > 7)
                {
                    explodeffifo = 0;
                }
                if (num22 == 2 && Extra[num20].Alive > 0 && --Extra[num20].Alive <= 0)
                {
                    Extra[num20].Mode = 14;
                }
                if (num22 == 1 && Extra[num20].Alive > 0)
                {
                    Extra[num20].Alive -= 2;
                    if (Extra[num20].Alive <= 0)
                    {
                        Extra[num20].Mode = 14;
                    }
                }
                if (num22 != 0)
                {
                    continue;
                }
                Extra[num20].Alive = 0;
                Object[num20].Visible = 0;
                Object[num20 + 12].Visible = 0;
                Object[num20 + 24].Visible = 0;
                ExplodeObjectAir(num20, 40, Object[num20].TranslateX, Object[num20].TranslateY, Object[num20].TranslateZ);
                percentage -= 10.0f;
                if (sound == 1)
                {
                    IDirectSoundBuffer_Play(DSndBuf[50 + exffifo], 0, 0, 0);
                    if (++exffifo > 3)
                    {
                        exffifo = 0;
                    }
                }
            }
            for (num20 = 210; num20 <= 217; num20++)
            {
                if (Object[num20].Visible != 1)
                {
                    continue;
                }
                num10 = Object[num20].TranslateX - num3;
                num11 = Object[num20].TranslateY - num4;
                num12 = Object[num20].TranslateZ - num5;
                num6 = sqrt(num10 * num10 + num11 * num11 + num12 * num12);
                if (!(num6 < 1270.0f))
                {
                    continue;
                }
                resetobjectmatrix(num20);
                if (Object[num20].RotateZ != 0.0f)
                {
                    rotatez(num20);
                }
                if (Object[num20].RotateX != 0.0f)
                {
                    rotatex(num20);
                }
                if (Object[num20].RotateY != 0.0f)
                {
                    rotatey(num20);
                }
                Object[num20].Mat10 = Object[num20].TranslateX;
                Object[num20].Mat11 = Object[num20].TranslateY;
                Object[num20].Mat12 = Object[num20].TranslateZ;
                num22 = Intersection(num20, 6, num13, num14, num15, num7, num8, num9, 500.0f);
                if (num22 < 0)
                {
                    continue;
                }
                Tracer[num19].Visible = 0;
                ExplodeF[explodeffifo].Visible = 1;
                ExplodeF[explodeffifo].TranslateX = num13;
                ExplodeF[explodeffifo].TranslateY = num14;
                ExplodeF[explodeffifo].TranslateZ = num15;
                ExplodeF[explodeffifo].ScaleX = 2.5f;
                ExplodeF[explodeffifo].ScaleY = 2.5f;
                Texture[33 + explodeffifo].frame = 0;
                if (++explodeffifo > 7)
                {
                    explodeffifo = 0;
                }
                if (num22 == 2 && Extra[num20].Alive > 0 && --Extra[num20].Alive <= 0)
                {
                    Extra[num20].Mode = 5;
                }
                if (num22 == 1 && Extra[num20].Alive > 0)
                {
                    Extra[num20].Alive -= 2;
                    if (Extra[num20].Alive <= 0)
                    {
                        Extra[num20].Mode = 5;
                    }
                }
                if (num22 != 0)
                {
                    continue;
                }
                ExplodeObjectAir(num20, 40, Object[num20].TranslateX, Object[num20].TranslateY, Object[num20].TranslateZ);
                num26 = num20 - 210;
                Object[num20 + 8].Visible = 0;
                Object[num20 + 16].Visible = 0;
                Object[num20 + 24].Visible = 0;
                Object[num20 + 32].Visible = 0;
                num24 = drop[num26].troops1 + drop[num26].troops2;
                percentage -= num24;
                if (sound == 1)
                {
                    IDirectSoundBuffer_Play(DSndBuf[50 + exffifo], 0, 0, 0);
                    if (++exffifo > 3)
                    {
                        exffifo = 0;
                    }
                }
            }
        }
        for (num19 = 0; num19 < 6; num19++)
        {
            if (Projectile[num19].Visible != 1)
            {
                continue;
            }
            num13 = Projectile[num19].TranslateX;
            num14 = Projectile[num19].TranslateY;
            num15 = Projectile[num19].TranslateZ;
            num3 = num13 + Projectile[num19].TranslateXInc;
            num4 = num14 + Projectile[num19].TranslateYInc;
            num5 = num15 + Projectile[num19].TranslateZInc;
            Projectile[num19].TranslateX = num3;
            Projectile[num19].TranslateY = num4;
            Projectile[num19].TranslateZ = num5;
            num7 = Projectile[num19].TranslateXInc * 0.0025f;
            num8 = Projectile[num19].TranslateYInc * 0.0025f;
            num9 = Projectile[num19].TranslateZInc * 0.0025f;
            Projectile[num19].TranslateYInc -= 0.16f;
            if (num3 < -25000.0f || num3 > 25000.0f || num5 < -25000.0f || num5 > 25000.0f || num4 > 10000.0f)
            {
                Projectile[num19].Visible = 0;
            }
            else if (fabs(num3) >= 15000.0f || fabs(num5) >= 15000.0f)
            {
                if (num4 < 0.0f)
                {
                    Projectile[num19].Visible = 0;
                }
            }
            else
            {
                hmapx = (int)((num3 + 15000.0f) * 0.05f);
                hmapz = (int)((num5 + 15000.0f) * 0.05f);
                hdata = H(hmapx + hmapz * 1501);
                num17 = (float)hdata * 8.0f;
                if (num4 < num17)
                {
                    Projectile[num19].Visible = 0;
                    ExplodeV[explodevfifo].Visible = 1;
                    ExplodeV[explodevfifo].TranslateX = num3;
                    ExplodeV[explodevfifo].TranslateY = num17;
                    ExplodeV[explodevfifo].TranslateZ = num5;
                    Texture[25 + explodevfifo].frame = 0;
                    if (++explodevfifo > 7)
                    {
                        explodevfifo = 0;
                    }
                    if (sound == 1)
                    {
                        IDirectSoundBuffer_Play(DSndBuf[54 + exmfifo], 0, 0, 0);
                        if (++exmfifo > 5)
                        {
                            exmfifo = 0;
                        }
                    }
                    if (fabs(num3) > 400.0f || fabs(num5) > 400.0f)
                    {
                        for (num20 = 0; num20 < 6; num20++)
                        {
                            SmokeB[smokebfifo].Visible = 1;
                            SmokeB[smokebfifo].TranslateY = num17;
                            num18 = ((float)rand() - 16384.0f) * 0.004f;
                            SmokeB[smokebfifo].TranslateX = num3 + num18;
                            num18 = ((float)rand() - 16384.0f) * 0.004f;
                            SmokeB[smokebfifo].TranslateZ = num5 + num18;
                            SmokeB[smokebfifo].TranslateXInc = ((float)rand() - 16384.0f) * 0.004f;
                            SmokeB[smokebfifo].TranslateZInc = ((float)rand() - 16384.0f) * 0.004f;
                            SmokeB[smokebfifo].TranslateYInc = (float)rand() * 0.003f;
                            SmokeB[smokebfifo].Shade = 1.0f;
                            smokecountb[smokebfifo] = 0;
                            if (++smokebfifo > 155)
                            {
                                smokebfifo = 120;
                            }
                        }
                    }
                    num22 = 85;
                    for (num20 = 358; num20 <= 453; num20++)
                    {
                        if (Object[num20].Visible == 1 && Extra[num20].Mode >= 2 && Extra[num20].Mode <= 41)
                        {
                            num10 = Object[num20].TranslateX - num3;
                            num12 = Object[num20].TranslateZ - num5;
                            num6 = sqrt(num10 * num10 + num12 * num12);
                            if (num6 < 400.0f)
                            {
                                percentage--;
                                Extra[num20].TranslateX = num10 * 0.05f;
                                Extra[num20].TranslateZ = num12 * 0.05f;
                                Extra[num20].TranslateY = (float)rand() * 0.0005f + 20.0f;
                                Object[num20].RotateZ = 0.0f;
                                Object[num20].RotateZInc = ((float)rand() - 16384.0f) * 0.0005f;
                                randomnumber = rand() >> 12;
                                if (randomnumber == 0 || randomnumber == 1)
                                {
                                    Texture[num22].frame = 138;
                                    Extra[num20].Mode = 70;
                                }
                                if (randomnumber == 2 || randomnumber == 3)
                                {
                                    Texture[num22].frame = 146;
                                    Extra[num20].Mode = 71;
                                }
                                if (randomnumber == 4 || randomnumber == 5)
                                {
                                    Texture[num22].frame = 154;
                                    Extra[num20].Mode = 72;
                                }
                                if (randomnumber == 6)
                                {
                                    Texture[num22].frame = 222;
                                    Extra[num20].Mode = 73;
                                }
                                if (randomnumber == 7)
                                {
                                    Texture[num22].frame = 270;
                                    Extra[num20].Mode = 74;
                                }
                            }
                        }
                        num22++;
                    }
                }
            }
            for (num20 = 178; num20 <= 185; num20++)
            {
                if (Object[num20].Visible != 1)
                {
                    continue;
                }
                num10 = Object[num20].TranslateX - num3;
                num11 = Object[num20].TranslateY - num4;
                num12 = Object[num20].TranslateZ - num5;
                num6 = sqrt(num10 * num10 + num11 * num11 + num12 * num12);
                if (!(num6 < 900.0f))
                {
                    continue;
                }
                resetobjectmatrix(num20);
                if (Object[num20].RotateZ != 0.0f)
                {
                    rotatez(num20);
                }
                if (Object[num20].RotateX != 0.0f)
                {
                    rotatex(num20);
                }
                if (Object[num20].RotateY != 0.0f)
                {
                    rotatey(num20);
                }
                Object[num20].Mat10 = Object[num20].TranslateX;
                Object[num20].Mat11 = Object[num20].TranslateY;
                Object[num20].Mat12 = Object[num20].TranslateZ;
                num22 = Intersection(num20, 5, num13, num14, num15, num7, num8, num9, 400.0f);
                if (num22 < 0)
                {
                    continue;
                }
                Projectile[num19].Visible = 0;
                Object[num20].Visible = 0;
                Object[num20 + 8].Visible = 0;
                Object[num20 + 16].Visible = 0;
                Object[num20 + 24].Visible = 0;
                ExplodeObjectAir(num20, 40, Object[num20].TranslateX, Object[num20].TranslateY, Object[num20].TranslateZ);
                if (Extra[num20].Mode <= 7)
                {
                    percentage -= 6.0f;
                }
                if (sound == 1)
                {
                    IDirectSoundBuffer_Play(DSndBuf[50 + exffifo], 0, 0, 0);
                    if (++exffifo > 3)
                    {
                        exffifo = 0;
                    }
                }
            }
            for (num20 = 294; num20 <= 357; num20++)
            {
                if (Object[num20].Visible != 1)
                {
                    continue;
                }
                num10 = Object[num20].TranslateX - num3;
                num11 = Object[num20].TranslateY - num4;
                num12 = Object[num20].TranslateZ - num5;
                num6 = sqrt(num10 * num10 + num11 * num11 + num12 * num12);
                if (!(num6 < 700.0f))
                {
                    continue;
                }
                resetobjectmatrix(num20);
                if (Object[num20].RotateZ != 0.0f)
                {
                    rotatez(num20);
                }
                if (Object[num20].RotateX != 0.0f)
                {
                    rotatex(num20);
                }
                if (Object[num20].RotateY != 0.0f)
                {
                    rotatey(num20);
                }
                Object[num20].Mat10 = Object[num20].TranslateX;
                Object[num20].Mat11 = Object[num20].TranslateY;
                Object[num20].Mat12 = Object[num20].TranslateZ;
                num22 = Intersection(num20, 7, num13, num14, num15, num7, num8, num9, 400.0f);
                if (num22 < 0)
                {
                    continue;
                }
                Projectile[num19].Visible = 0;
                Object[num20].Visible = 0;
                num24 = Object[num20].Child;
                Object[num24].Visible = 0;
                if (num24 >= 454 && num24 < 458)
                {
                    damage += 15;
                    framedelay = 150;
                    if (sound == 1)
                    {
                        IDirectSoundBuffer_Play(DSndBuf[27], 0, 0, 0);
                    }
                }
                if (num24 >= 458 && num24 < 462)
                {
                    bullets += 50;
                    framedelay = 150;
                    if (sound == 1)
                    {
                        IDirectSoundBuffer_Play(DSndBuf[27], 0, 0, 0);
                    }
                }
                if (num24 >= 462 && num24 < 466)
                {
                    rounds += 4;
                    framedelay = 150;
                    if (sound == 1)
                    {
                        IDirectSoundBuffer_Play(DSndBuf[27], 0, 0, 0);
                    }
                }
                if (num24 >= 466 && num24 < 469)
                {
                    missiles += 2;
                    framedelay = 150;
                    if (sound == 1)
                    {
                        IDirectSoundBuffer_Play(DSndBuf[27], 0, 0, 0);
                    }
                }
                if (num24 >= 358 && num24 <= 453)
                {
                    percentage--;
                }
                ExplodeF[explodeffifo].Visible = 1;
                ExplodeF[explodeffifo].TranslateX = num13;
                ExplodeF[explodeffifo].TranslateY = num14;
                ExplodeF[explodeffifo].TranslateZ = num15;
                ExplodeF[explodeffifo].ScaleX = 4.0f;
                ExplodeF[explodeffifo].ScaleY = 4.0f;
                Texture[33 + explodeffifo].frame = 0;
                if (++explodeffifo > 7)
                {
                    explodeffifo = 0;
                }
            }
            num11 = num4 - 800.0f;
            num6 = sqrt(num3 * num3 + num11 * num11 + num5 * num5);
            if (num6 < 250.0f)
            {
                Projectile[num19].Visible = 0;
                shakey = 2.0f;
                damage -= 5;
                if (sound == 1)
                {
                    IDirectSoundBuffer_Play(DSndBuf[60], 0, 0, 0);
                    if (++exhfifo > 1)
                    {
                        exhfifo = 0;
                    }
                }
            }
            if (num4 < 750.0f)
            {
                for (num20 = 37; num20 <= 48; num20++)
                {
                    if (Object[num20].Visible != 1)
                    {
                        continue;
                    }
                    num10 = Object[num20].TranslateX - num3;
                    num11 = Object[num20].TranslateY - num4;
                    num12 = Object[num20].TranslateZ - num5;
                    num6 = sqrt(num10 * num10 + num11 * num11 + num12 * num12);
                    if (!(num6 < 500.0f))
                    {
                        continue;
                    }
                    resetobjectmatrix(num20);
                    num22 = Intersection(num20, 0, num13, num14, num15, num7, num8, num9, 400.0f);
                    if (num22 < 0)
                    {
                        continue;
                    }
                    Projectile[num19].Visible = 0;
                    ExplodeF[explodeffifo].Visible = 1;
                    ExplodeF[explodeffifo].TranslateX = num13;
                    ExplodeF[explodeffifo].TranslateY = num14;
                    ExplodeF[explodeffifo].TranslateZ = num15;
                    ExplodeF[explodeffifo].ScaleX = 4.0f;
                    ExplodeF[explodeffifo].ScaleY = 4.0f;
                    Texture[33 + explodeffifo].frame = 0;
                    if (++explodeffifo > 7)
                    {
                        explodeffifo = 0;
                    }
                    if (Extra[num20].Mode != 0)
                    {
                        Object[num20 + 24].RotateX = -20.0f;
                        Extra[num20].Acceleration = -1.0f;
                        percentage -= 10.0f;
                    }
                    if (sound == 1)
                    {
                        IDirectSoundBuffer_Play(DSndBuf[50 + exffifo], 0, 0, 0);
                        if (++exffifo > 3)
                        {
                            exffifo = 0;
                        }
                    }
                    if (Extra[num20].Mode != 0)
                    {
                        Object[num20 + 12].TranslateX = Object[num20].TranslateX;
                        Object[num20 + 12].TranslateY = Object[num20].TranslateY;
                        Object[num20 + 12].TranslateZ = Object[num20].TranslateZ;
                        Object[num20 + 12].Parent = -1;
                        num17 = (float)rand() - 16384.0f;
                        Object[num20 + 12].RotateXInc = num17 / 8000.0f;
                        num17 = (float)rand() - 16384.0f;
                        Object[num20 + 12].RotateZInc = num17 / 8000.0f;
                        num17 = (float)rand() - 16384.0f;
                        Extra[num20 + 12].TranslateX = num17 / 1000.0f;
                        num17 = (float)rand() - 16384.0f;
                        Extra[num20 + 12].TranslateZ = num17 / 1000.0f;
                        Extra[num20 + 12].TranslateY = 40.0f;
                    }
                    Extra[num20].Mode = 0;
                }
                for (num20 = 73; num20 <= 84; num20++)
                {
                    if (Object[num20].Visible != 1)
                    {
                        continue;
                    }
                    num10 = Object[num20].TranslateX - num3;
                    num11 = Object[num20].TranslateY - num4;
                    num12 = Object[num20].TranslateZ - num5;
                    num6 = sqrt(num10 * num10 + num11 * num11 + num12 * num12);
                    if (!(num6 < 500.0f))
                    {
                        continue;
                    }
                    resetobjectmatrix(num20);
                    num22 = Intersection(num20, 1, num13, num14, num15, num7, num8, num9, 400.0f);
                    if (num22 < 0)
                    {
                        continue;
                    }
                    craash = num20;
                    Projectile[num19].Visible = 0;
                    Object[num20].Visible = 0;
                    Object[num20 + 12].Visible = 0;
                    if (Extra[num20].Alive == 1)
                    {
                        percentage -= 6.0f;
                    }
                    if (num20 >= 77)
                    {
                        percentage -= 5.0f;
                        Object[num20 + 20].Visible = 0;
                        Object[num20 + 28].Visible = 0;
                    }
                    if (num20 >= 81)
                    {
                        Object[num20 + 32].Visible = 0;
                        num21 = num20 - 81;
                        Object[472 + num21].Visible = 0;
                        Object[472 + num21 + 4].Visible = 0;
                    }
                    ExplodeObjectGround(num20, 20, Object[num20].TranslateX, Object[num20].TranslateY, Object[num20].TranslateZ);
                    if (sound == 1)
                    {
                        IDirectSoundBuffer_Play(DSndBuf[50 + exffifo], 0, 0, 0);
                        if (++exffifo > 3)
                        {
                            exffifo = 0;
                        }
                    }
                }
                continue;
            }
            for (num20 = 117; num20 <= 132; num20++)
            {
                if (Object[num20].Visible != 1)
                {
                    continue;
                }
                num10 = Object[num20].TranslateX - num3;
                num11 = Object[num20].TranslateY - num4;
                num12 = Object[num20].TranslateZ - num5;
                num6 = sqrt(num10 * num10 + num11 * num11 + num12 * num12);
                if (!(num6 < 670.0f))
                {
                    continue;
                }
                resetobjectmatrix(num20);
                if (Object[num20].RotateZ != 0.0f)
                {
                    rotatez(num20);
                }
                if (Object[num20].RotateX != 0.0f)
                {
                    rotatex(num20);
                }
                if (Object[num20].RotateY != 0.0f)
                {
                    rotatey(num20);
                }
                Object[num20].Mat10 = Object[num20].TranslateX;
                Object[num20].Mat11 = Object[num20].TranslateY;
                Object[num20].Mat12 = Object[num20].TranslateZ;
                num22 = Intersection(num20, 2, num13, num14, num15, num7, num8, num9, 400.0f);
                if (num22 < 0)
                {
                    continue;
                }
                Projectile[num19].Visible = 0;
                Extra[num20].Mode = 0;
                ExplodeObjectAir(num20, 40, Object[num20].TranslateX, Object[num20].TranslateY, Object[num20].TranslateZ);
                percentage -= 10.0f;
                if (sound == 1)
                {
                    IDirectSoundBuffer_Play(DSndBuf[50 + exffifo], 0, 0, 0);
                    if (++exffifo > 3)
                    {
                        exffifo = 0;
                    }
                }
            }
            for (num20 = 133; num20 <= 141; num20++)
            {
                if (Object[num20].Visible != 1)
                {
                    continue;
                }
                num10 = Object[num20].TranslateX - num3;
                num11 = Object[num20].TranslateY - num4;
                num12 = Object[num20].TranslateZ - num5;
                num6 = sqrt(num10 * num10 + num11 * num11 + num12 * num12);
                if (!(num6 < 640.0f))
                {
                    continue;
                }
                resetobjectmatrix(num20);
                if (Object[num20].RotateZ != 0.0f)
                {
                    rotatez(num20);
                }
                if (Object[num20].RotateX != 0.0f)
                {
                    rotatex(num20);
                }
                if (Object[num20].RotateY != 0.0f)
                {
                    rotatey(num20);
                }
                Object[num20].Mat10 = Object[num20].TranslateX;
                Object[num20].Mat11 = Object[num20].TranslateY;
                Object[num20].Mat12 = Object[num20].TranslateZ;
                num22 = Intersection(num20, 3, num13, num14, num15, num7, num8, num9, 400.0f);
                if (num22 < 0)
                {
                    continue;
                }
                Projectile[num19].Visible = 0;
                Extra[num20].Mode = 0;
                ExplodeObjectAir(num20, 40, Object[num20].TranslateX, Object[num20].TranslateY, Object[num20].TranslateZ);
                if (sound == 1)
                {
                    IDirectSoundBuffer_Play(DSndBuf[50 + exffifo], 0, 0, 0);
                    if (++exffifo > 3)
                    {
                        exffifo = 0;
                    }
                }
            }
            for (num20 = 142; num20 <= 153; num20++)
            {
                if (Object[num20].Visible != 1)
                {
                    continue;
                }
                num10 = Object[num20].TranslateX - num3;
                num11 = Object[num20].TranslateY - num4;
                num12 = Object[num20].TranslateZ - num5;
                num6 = sqrt(num10 * num10 + num11 * num11 + num12 * num12);
                if (!(num6 < 590.0f))
                {
                    continue;
                }
                resetobjectmatrix(num20);
                if (Object[num20].RotateZ != 0.0f)
                {
                    rotatez(num20);
                }
                if (Object[num20].RotateX != 0.0f)
                {
                    rotatex(num20);
                }
                if (Object[num20].RotateY != 0.0f)
                {
                    rotatey(num20);
                }
                Object[num20].Mat10 = Object[num20].TranslateX;
                Object[num20].Mat11 = Object[num20].TranslateY;
                Object[num20].Mat12 = Object[num20].TranslateZ;
                num22 = Intersection(num20, 4, num13, num14, num15, num7, num8, num9, 400.0f);
                if (num22 < 0)
                {
                    continue;
                }
                Projectile[num19].Visible = 0;
                Object[num20].Visible = 0;
                Object[num20 + 12].Visible = 0;
                Object[num20 + 24].Visible = 0;
                ExplodeObjectAir(num20, 40, Object[num20].TranslateX, Object[num20].TranslateY, Object[num20].TranslateZ);
                percentage -= 10.0f;
                if (sound == 1)
                {
                    IDirectSoundBuffer_Play(DSndBuf[50 + exffifo], 0, 0, 0);
                    if (++exffifo > 3)
                    {
                        exffifo = 0;
                    }
                }
            }
            for (num20 = 210; num20 <= 217; num20++)
            {
                if (Object[num20].Visible != 1)
                {
                    continue;
                }
                num10 = Object[num20].TranslateX - num3;
                num11 = Object[num20].TranslateY - num4;
                num12 = Object[num20].TranslateZ - num5;
                num6 = sqrt(num10 * num10 + num11 * num11 + num12 * num12);
                if (!(num6 < 1270.0f))
                {
                    continue;
                }
                resetobjectmatrix(num20);
                if (Object[num20].RotateZ != 0.0f)
                {
                    rotatez(num20);
                }
                if (Object[num20].RotateX != 0.0f)
                {
                    rotatex(num20);
                }
                if (Object[num20].RotateY != 0.0f)
                {
                    rotatey(num20);
                }
                Object[num20].Mat10 = Object[num20].TranslateX;
                Object[num20].Mat11 = Object[num20].TranslateY;
                Object[num20].Mat12 = Object[num20].TranslateZ;
                num22 = Intersection(num20, 6, num13, num14, num15, num7, num8, num9, 400.0f);
                if (num22 < 0)
                {
                    continue;
                }
                Projectile[num19].Visible = 0;
                ExplodeObjectAir(num20, 40, Object[num20].TranslateX, Object[num20].TranslateY, Object[num20].TranslateZ);
                num26 = num20 - 210;
                Object[num20 + 8].Visible = 0;
                Object[num20 + 16].Visible = 0;
                Object[num20 + 24].Visible = 0;
                Object[num20 + 32].Visible = 0;
                num24 = drop[num26].troops1 + drop[num26].troops2;
                percentage -= num24;
                if (sound == 1)
                {
                    IDirectSoundBuffer_Play(DSndBuf[50 + exffifo], 0, 0, 0);
                    if (++exffifo > 3)
                    {
                        exffifo = 0;
                    }
                }
            }
        }
        for (num19 = 470; num19 <= 471; num19++)
        {
            if (Object[num19].Visible != 1)
            {
                continue;
            }
            num13 = Object[num19].TranslateX;
            num14 = Object[num19].TranslateY;
            num15 = Object[num19].TranslateZ;
            SmokeW[trailwfifo].Visible = 1;
            SmokeW[trailwfifo].TranslateX = Object[num19].TranslateX;
            SmokeW[trailwfifo].TranslateY = Object[num19].TranslateY;
            SmokeW[trailwfifo].TranslateZ = Object[num19].TranslateZ;
            SmokeW[trailwfifo].ScaleX = 0.2f;
            SmokeW[trailwfifo].ScaleY = 0.2f;
            SmokeW[trailwfifo].Shade = 1.0f;
            if (daytime == 0)
            {
                SmokeW[trailwfifo].Shade = 0.25f;
            }
            if (++trailwfifo > 119)
            {
                trailwfifo = 0;
            }
            smokecountw[trailwfifo] = 0;
            if (Extra[num19].Alive < 120 && Object[num19].TranslateY > 800.0f)
            {
                num21 = 0;
                num16 = 0.0f;
                num3 = Object[num19].TranslateX;
                num4 = Object[num19].TranslateY;
                num5 = Object[num19].TranslateZ;
                Extra[num19].Mode = 0;
                for (num20 = 117; num20 <= 217; num20++)
                {
                    if (num20 == 154)
                    {
                        num20 = 178;
                    }
                    if (num20 == 186)
                    {
                        num20 = 210;
                    }
                    if (Object[num20].Visible == 1)
                    {
                        num7 = Object[num20].TranslateX - num3;
                        num8 = Object[num20].TranslateY - num4;
                        num9 = Object[num20].TranslateZ - num5;
                        num6 = 1.0f / sqrt(num7 * num7 + num8 * num8 + num9 * num9);
                        num7 *= num6;
                        num8 *= num6;
                        num9 *= num6;
                        num6 = num7 * Extra[num19].VectorX + num8 * Extra[num19].VectorY + num9 * Extra[num19].VectorZ;
                        if (num6 >= 0.8f && num6 > num16)
                        {
                            Extra[num19].Mode = 1;
                            num16 = num6;
                            num21 = num20;
                        }
                    }
                }
                if (Extra[num19].Mode == 1)
                {
                    num7 = Object[num21].TranslateX - num3;
                    num8 = Object[num21].TranslateY - num4;
                    num9 = Object[num21].TranslateZ - num5;
                    num17 = 1.0f / sqrt(num7 * num7 + num8 * num8 + num9 * num9);
                    num7 *= num17;
                    num8 *= num17;
                    num9 *= num17;
                    num = asin(num8) * 57.29578f;
                    num2 = asin(Extra[num19].VectorY) * 57.29578f;
                    num17 = num - num2;
                    if (num17 > 5.0f)
                    {
                        num17 = 5.0f;
                    }
                    if (num17 < -5.0f)
                    {
                        num17 = -5.0f;
                    }
                    Object[num19].RotateX += num17;
                    num = acos(0.0f - num9) * 57.29578f;
                    num2 = acos(0.0f - Extra[num19].VectorZ) * 57.29578f;
                    if (num7 > 0.0f)
                    {
                        num *= -1.0f;
                    }
                    if (Extra[num19].VectorX > 0.0f)
                    {
                        num2 *= -1.0f;
                    }
                    num17 = num - num2;
                    if (num17 > 40.0f)
                    {
                        num17 -= 360.0f;
                    }
                    else if (num17 < -40.0f)
                    {
                        num17 += 360.0f;
                    }
                    if (num17 > 5.0f)
                    {
                        num17 = 5.0f;
                    }
                    if (num17 < -5.0f)
                    {
                        num17 = -5.0f;
                    }
                    Object[num19].RotateY += num17;
                    resetobjectmatrix(num19);
                    rotatex(num19);
                    rotatey(num19);
                    Extra[num19].VectorX = -1.0f * Object[num19].Mat7;
                    Extra[num19].VectorY = -1.0f * Object[num19].Mat8;
                    Extra[num19].VectorZ = -1.0f * Object[num19].Mat9;
                }
            }
            Object[num19].TranslateX += Extra[num19].VectorX * 280.0f;
            Object[num19].TranslateY += Extra[num19].VectorY * 280.0f;
            Object[num19].TranslateZ += Extra[num19].VectorZ * 280.0f;
            if (--Extra[num19].Alive == 0)
            {
                Object[num19].Visible = 0;
            }
            if (fabs(Object[num19].TranslateX) > 25000.0f || fabs(Object[num19].TranslateZ) > 25000.0f || Object[num19].TranslateY > 10000.0f)
            {
                Object[num19].Visible = 0;
                continue;
            }
            if (fabs(Object[num19].TranslateX) >= 15000.0f || fabs(Object[num19].TranslateZ) >= 15000.0f)
            {
                if (Object[num19].TranslateY < 0.0f)
                {
                    Object[num19].Visible = 0;
                }
                continue;
            }
            hmapx = (int)((Object[num19].TranslateX + 15000.0f) * 0.05f);
            hmapz = (int)((Object[num19].TranslateZ + 15000.0f) * 0.05f);
            hdata = H(hmapx + hmapz * 1501);
            num4 = (float)hdata * 8.0f;
            if (Object[num19].TranslateY < num4)
            {
                num3 = Object[num19].TranslateX;
                num5 = Object[num19].TranslateZ;
                Object[num19].Visible = 0;
                ExplodeV[explodevfifo].Visible = 1;
                ExplodeV[explodevfifo].TranslateX = num3;
                ExplodeV[explodevfifo].TranslateY = num4;
                ExplodeV[explodevfifo].TranslateZ = num5;
                Texture[25 + explodevfifo].frame = 0;
                if (++explodevfifo > 7)
                {
                    explodevfifo = 0;
                }
                if (sound == 1)
                {
                    IDirectSoundBuffer_Play(DSndBuf[54 + exmfifo], 0, 0, 0);
                    if (++exmfifo > 5)
                    {
                        exmfifo = 0;
                    }
                }
                if (fabs(num3) > 400.0f || fabs(num5) > 400.0f)
                {
                    for (num20 = 0; num20 < 6; num20++)
                    {
                        SmokeB[smokebfifo].Visible = 1;
                        SmokeB[smokebfifo].TranslateY = num4;
                        num18 = ((float)rand() - 16384.0f) * 0.004f;
                        SmokeB[smokebfifo].TranslateX = num3 + num18;
                        num18 = ((float)rand() - 16384.0f) * 0.004f;
                        SmokeB[smokebfifo].TranslateZ = num5 + num18;
                        SmokeB[smokebfifo].TranslateXInc = ((float)rand() - 16384.0f) * 0.004f;
                        SmokeB[smokebfifo].TranslateZInc = ((float)rand() - 16384.0f) * 0.004f;
                        SmokeB[smokebfifo].TranslateYInc = (float)rand() * 0.003f;
                        SmokeB[smokebfifo].Shade = 1.0f;
                        smokecountb[smokebfifo] = 0;
                        if (++smokebfifo > 155)
                        {
                            smokebfifo = 120;
                        }
                    }
                }
                num22 = 85;
                for (num20 = 358; num20 <= 453; num20++)
                {
                    if (Object[num20].Visible == 1 && Extra[num20].Mode >= 2 && Extra[num20].Mode <= 41)
                    {
                        num10 = Object[num20].TranslateX - num3;
                        num12 = Object[num20].TranslateZ - num5;
                        num6 = sqrt(num10 * num10 + num12 * num12);
                        if (num6 < 400.0f)
                        {
                            percentage--;
                            Extra[num20].TranslateX = num10 * 0.05f;
                            Extra[num20].TranslateZ = num12 * 0.05f;
                            Extra[num20].TranslateY = (float)rand() * 0.0005f + 20.0f;
                            Object[num20].RotateZ = 0.0f;
                            Object[num20].RotateZInc = ((float)rand() - 16384.0f) * 0.0005f;
                            randomnumber = rand() >> 12;
                            if (randomnumber == 0 || randomnumber == 1)
                            {
                                Texture[num22].frame = 138;
                                Extra[num20].Mode = 70;
                            }
                            if (randomnumber == 2 || randomnumber == 3)
                            {
                                Texture[num22].frame = 146;
                                Extra[num20].Mode = 71;
                            }
                            if (randomnumber == 4 || randomnumber == 5)
                            {
                                Texture[num22].frame = 154;
                                Extra[num20].Mode = 72;
                            }
                            if (randomnumber == 6)
                            {
                                Texture[num22].frame = 222;
                                Extra[num20].Mode = 73;
                            }
                            if (randomnumber == 7)
                            {
                                Texture[num22].frame = 270;
                                Extra[num20].Mode = 74;
                            }
                        }
                    }
                    num22++;
                }
            }
            if (Object[num19].TranslateY < 800.0f)
            {
                for (num20 = 37; num20 <= 48; num20++)
                {
                    if (Object[num20].Visible != 1)
                    {
                        continue;
                    }
                    num3 = Object[num20].TranslateX - Object[num19].TranslateX;
                    num4 = Object[num20].TranslateY - Object[num19].TranslateY;
                    num5 = Object[num20].TranslateZ - Object[num19].TranslateZ;
                    num6 = sqrt(num3 * num3 + num4 * num4 + num5 * num5);
                    if (!(num6 < 500.0f))
                    {
                        continue;
                    }
                    num7 = Extra[num19].VectorX;
                    num8 = Extra[num19].VectorY;
                    num9 = Extra[num19].VectorZ;
                    num3 = Object[num19].TranslateX - Extra[num19].VectorX * 280.0f;
                    num4 = Object[num19].TranslateY - Extra[num19].VectorY * 280.0f;
                    num5 = Object[num19].TranslateZ - Extra[num19].VectorZ * 280.0f;
                    num22 = Intersection(num20, 0, num3, num4, num5, num7, num8, num9, 280.0f);
                    if (num22 < 0)
                    {
                        continue;
                    }
                    Object[num19].Visible = 0;
                    ExplodeF[explodeffifo].Visible = 1;
                    ExplodeF[explodeffifo].TranslateX = num13;
                    ExplodeF[explodeffifo].TranslateY = num14;
                    ExplodeF[explodeffifo].TranslateZ = num15;
                    ExplodeF[explodeffifo].ScaleX = 4.0f;
                    ExplodeF[explodeffifo].ScaleY = 4.0f;
                    Texture[33 + explodeffifo].frame = 0;
                    if (++explodeffifo > 7)
                    {
                        explodeffifo = 0;
                    }
                    if (Extra[num20].Mode != 0)
                    {
                        Object[num20 + 24].RotateX = -20.0f;
                        Extra[num20].Acceleration = -1.0f;
                        percentage -= 10.0f;
                    }
                    if (sound == 1)
                    {
                        IDirectSoundBuffer_Play(DSndBuf[50 + exffifo], 0, 0, 0);
                        if (++exffifo > 3)
                        {
                            exffifo = 0;
                        }
                    }
                    if (Extra[num20].Mode != 0)
                    {
                        Object[num20 + 12].TranslateX = Object[num20].TranslateX;
                        Object[num20 + 12].TranslateY = Object[num20].TranslateY;
                        Object[num20 + 12].TranslateZ = Object[num20].TranslateZ;
                        Object[num20 + 12].Parent = -1;
                        num17 = (float)rand() - 16384.0f;
                        Object[num20 + 12].RotateXInc = num17 / 8000.0f;
                        num17 = (float)rand() - 16384.0f;
                        Object[num20 + 12].RotateZInc = num17 / 8000.0f;
                        num17 = (float)rand() - 16384.0f;
                        Extra[num20 + 12].TranslateX = num17 / 1000.0f;
                        num17 = (float)rand() - 16384.0f;
                        Extra[num20 + 12].TranslateZ = num17 / 1000.0f;
                        Extra[num20 + 12].TranslateY = 40.0f;
                    }
                    Extra[num20].Mode = 0;
                }
                for (num20 = 73; num20 <= 84; num20++)
                {
                    if (Object[num20].Visible != 1)
                    {
                        continue;
                    }
                    num3 = Object[num20].TranslateX - Object[num19].TranslateX;
                    num4 = Object[num20].TranslateY - Object[num19].TranslateY;
                    num5 = Object[num20].TranslateZ - Object[num19].TranslateZ;
                    num6 = sqrt(num3 * num3 + num4 * num4 + num5 * num5);
                    if (!(num6 < 500.0f))
                    {
                        continue;
                    }
                    num7 = Extra[num19].VectorX;
                    num8 = Extra[num19].VectorY;
                    num9 = Extra[num19].VectorZ;
                    num3 = Object[num19].TranslateX - Extra[num19].VectorX * 280.0f;
                    num4 = Object[num19].TranslateY - Extra[num19].VectorY * 280.0f;
                    num5 = Object[num19].TranslateZ - Extra[num19].VectorZ * 280.0f;
                    num22 = Intersection(num20, 1, num3, num4, num5, num7, num8, num9, 280.0f);
                    if (num22 < 0)
                    {
                        continue;
                    }
                    craash = num20;
                    Object[num19].Visible = 0;
                    Object[num20].Visible = 0;
                    Object[num20 + 12].Visible = 0;
                    if (Extra[num20].Alive == 1)
                    {
                        percentage -= 6.0f;
                    }
                    if (num20 >= 77)
                    {
                        percentage -= 5.0f;
                        Object[num20 + 20].Visible = 0;
                        Object[num20 + 28].Visible = 0;
                    }
                    if (num20 >= 81)
                    {
                        Object[num20 + 32].Visible = 0;
                        num21 = num20 - 81;
                        Object[472 + num21].Visible = 0;
                        Object[472 + num21 + 4].Visible = 0;
                    }
                    ExplodeObjectGround(num20, 20, Object[num20].TranslateX, Object[num20].TranslateY, Object[num20].TranslateZ);
                    if (sound == 1)
                    {
                        IDirectSoundBuffer_Play(DSndBuf[50 + exffifo], 0, 0, 0);
                        if (++exffifo > 3)
                        {
                            exffifo = 0;
                        }
                    }
                }
                for (num20 = 178; num20 <= 185; num20++)
                {
                    if (Object[num20].Visible != 1)
                    {
                        continue;
                    }
                    num3 = Object[num20].TranslateX - Object[num19].TranslateX;
                    num4 = Object[num20].TranslateY - Object[num19].TranslateY;
                    num5 = Object[num20].TranslateZ - Object[num19].TranslateZ;
                    num6 = sqrt(num3 * num3 + num4 * num4 + num5 * num5);
                    if (!(num6 < 900.0f))
                    {
                        continue;
                    }
                    num7 = Extra[num19].VectorX;
                    num8 = Extra[num19].VectorY;
                    num9 = Extra[num19].VectorZ;
                    num3 = Object[num19].TranslateX - Extra[num19].VectorX * 280.0f;
                    num4 = Object[num19].TranslateY - Extra[num19].VectorY * 280.0f;
                    num5 = Object[num19].TranslateZ - Extra[num19].VectorZ * 280.0f;
                    resetobjectmatrix(num20);
                    if (Object[num20].RotateZ != 0.0f)
                    {
                        rotatez(num20);
                    }
                    if (Object[num20].RotateX != 0.0f)
                    {
                        rotatex(num20);
                    }
                    if (Object[num20].RotateY != 0.0f)
                    {
                        rotatey(num20);
                    }
                    Object[num20].Mat10 = Object[num20].TranslateX;
                    Object[num20].Mat11 = Object[num20].TranslateY;
                    Object[num20].Mat12 = Object[num20].TranslateZ;
                    num22 = Intersection(num20, 5, num3, num4, num5, num7, num8, num9, 280.0f);
                    if (num22 < 0)
                    {
                        continue;
                    }
                    Object[num19].Visible = 0;
                    Object[num20].Visible = 0;
                    Object[num20 + 8].Visible = 0;
                    Object[num20 + 16].Visible = 0;
                    Object[num20 + 24].Visible = 0;
                    ExplodeObjectAir(num20, 40, Object[num20].TranslateX, Object[num20].TranslateY, Object[num20].TranslateZ);
                    if (Extra[num20].Mode <= 7)
                    {
                        percentage -= 6.0f;
                    }
                    if (sound == 1)
                    {
                        IDirectSoundBuffer_Play(DSndBuf[50 + exffifo], 0, 0, 0);
                        if (++exffifo > 3)
                        {
                            exffifo = 0;
                        }
                    }
                }
            }
            if (!(Object[num19].TranslateY >= 800.0f))
            {
                continue;
            }
            for (num20 = 117; num20 <= 217; num20++)
            {
                if (num20 == 154)
                {
                    num20 = 178;
                }
                if (num20 == 186)
                {
                    num20 = 210;
                }
                if (Object[num20].Visible != 1)
                {
                    continue;
                }
                num3 = Object[num20].TranslateX - Object[num19].TranslateX;
                num4 = Object[num20].TranslateY - Object[num19].TranslateY;
                num5 = Object[num20].TranslateZ - Object[num19].TranslateZ;
                num6 = sqrt(num3 * num3 + num4 * num4 + num5 * num5);
                if (!(num6 < 300.0f))
                {
                    continue;
                }
                Object[num19].Visible = 0;
                Object[num20].Visible = 0;
                if (num20 >= 117 && num20 <= 132)
                {
                    percentage -= 10.0f;
                }
                if (num20 >= 142 && num20 <= 153)
                {
                    Object[num20 + 12].Visible = 0;
                    Object[num20 + 24].Visible = 0;
                    percentage -= 10.0f;
                }
                if (num20 >= 178 && num20 <= 185)
                {
                    Object[num20 + 8].Visible = 0;
                    Object[num20 + 16].Visible = 0;
                    Object[num20 + 24].Visible = 0;
                    if (Extra[num20].Mode <= 7)
                    {
                        percentage -= 6.0f;
                    }
                }
                if (num20 >= 210 && num20 <= 217)
                {
                    num26 = num20 - 210;
                    Object[num20 + 8].Visible = 0;
                    Object[num20 + 16].Visible = 0;
                    Object[num20 + 24].Visible = 0;
                    Object[num20 + 32].Visible = 0;
                    num24 = drop[num26].troops1 + drop[num26].troops2;
                    percentage -= num24;
                }
                ExplodeObjectAir(num20, 40, Object[num20].TranslateX, Object[num20].TranslateY, Object[num20].TranslateZ);
                if (sound == 1)
                {
                    IDirectSoundBuffer_Play(DSndBuf[50 + exffifo], 0, 0, 0);
                    if (++exffifo > 3)
                    {
                        exffifo = 0;
                    }
                }
            }
        }
        num23 = 16;
        for (num19 = 480; num19 <= 519; num19++)
        {
            if (Object[num19].Visible == 1)
            {
                if (num19 <= 495)
                {
                    if (ExplodeF[num23].Visible == 0)
                    {
                        Texture[33 + num23].frame = 2;
                        ExplodeF[num23].Visible = 1;
                    }
                    ExplodeF[num23].TranslateX = Object[num19].TranslateX + Extra[num19].VectorX * 200.0f;
                    ExplodeF[num23].TranslateY = Object[num19].TranslateY + Extra[num19].VectorY * 200.0f;
                    ExplodeF[num23].TranslateZ = Object[num19].TranslateZ + Extra[num19].VectorZ * 200.0f;
                    Object[num19].TranslateX += Extra[num19].VectorX * 280.0f;
                    Object[num19].TranslateY += Extra[num19].VectorY * 280.0f;
                    Object[num19].TranslateZ += Extra[num19].VectorZ * 280.0f;
                    if (--Extra[num19].Alive == 0)
                    {
                        Object[num19].Visible = 0;
                    }
                }
                else
                {
                    Object[num19].TranslateX += Extra[num19].VectorX * Extra[num19].Velocity;
                    Object[num19].TranslateY += Extra[num19].Acceleration;
                    Object[num19].TranslateZ += Extra[num19].VectorZ * Extra[num19].Velocity;
                    Extra[num19].Acceleration -= 1.5f;
                    Extra[num19].Velocity--;
                    if (Extra[num19].Velocity < 0.0f)
                    {
                        Extra[num19].Velocity = 0.0f;
                    }
                }
                if (fabs(Object[num19].TranslateX) > 25000.0f || fabs(Object[num19].TranslateZ) > 25000.0f || Object[num19].TranslateY > 10000.0f)
                {
                    Object[num19].Visible = 0;
                }
                else if (fabs(Object[num19].TranslateX) >= 15000.0f || fabs(Object[num19].TranslateZ) >= 15000.0f)
                {
                    if (Object[num19].TranslateY < 0.0f)
                    {
                        Object[num19].Visible = 0;
                    }
                }
                else
                {
                    hmapx = (int)((Object[num19].TranslateX + 15000.0f) * 0.05f);
                    hmapz = (int)((Object[num19].TranslateZ + 15000.0f) * 0.05f);
                    hdata = H(hmapx + hmapz * 1501);
                    num4 = (float)hdata * 8.0f;
                    num3 = Object[num19].TranslateX;
                    num5 = Object[num19].TranslateZ;
                    if (Object[num19].TranslateY < num4)
                    {
                        Object[num19].Visible = 0;
                        num6 = sqrt(num3 * num3 + num5 * num5);
                        ExplodeV[explodevfifo].Visible = 1;
                        ExplodeV[explodevfifo].TranslateX = num3;
                        ExplodeV[explodevfifo].TranslateY = num4;
                        ExplodeV[explodevfifo].TranslateZ = num5;
                        Texture[25 + explodevfifo].frame = 0;
                        if (++explodevfifo > 7)
                        {
                            explodevfifo = 0;
                        }
                        if (num6 > 400.0f)
                        {
                            for (num20 = 0; num20 < 6; num20++)
                            {
                                SmokeB[smokebfifo].Visible = 1;
                                SmokeB[smokebfifo].TranslateY = num4;
                                num18 = ((float)rand() - 16384.0f) * 0.004f;
                                SmokeB[smokebfifo].TranslateX = num3 + num18;
                                num18 = ((float)rand() - 16384.0f) * 0.004f;
                                SmokeB[smokebfifo].TranslateZ = num5 + num18;
                                SmokeB[smokebfifo].TranslateXInc = ((float)rand() - 16384.0f) * 0.004f;
                                SmokeB[smokebfifo].TranslateZInc = ((float)rand() - 16384.0f) * 0.004f;
                                SmokeB[smokebfifo].TranslateYInc = (float)rand() * 0.003f;
                                SmokeB[smokebfifo].Shade = 1.0f;
                                smokecountb[smokebfifo] = 0;
                                if (++smokebfifo > 155)
                                {
                                    smokebfifo = 120;
                                }
                            }
                        }
                        num22 = 85;
                        for (num20 = 358; num20 <= 453; num20++)
                        {
                            if (Object[num20].Visible == 1 && Extra[num20].Mode >= 2 && Extra[num20].Mode <= 41)
                            {
                                num10 = Object[num20].TranslateX - num3;
                                num12 = Object[num20].TranslateZ - num5;
                                num6 = sqrt(num10 * num10 + num12 * num12);
                                if (num6 < 500.0f)
                                {
                                    percentage--;
                                    Extra[num20].TranslateX = num10 * 0.05f;
                                    Extra[num20].TranslateZ = num12 * 0.05f;
                                    Extra[num20].TranslateY = (float)rand() * 0.0005f + 20.0f;
                                    Object[num20].RotateZ = 0.0f;
                                    Object[num20].RotateZInc = ((float)rand() - 16384.0f) * 0.0005f;
                                    randomnumber = rand() >> 12;
                                    if (randomnumber == 0 || randomnumber == 1)
                                    {
                                        Texture[num22].frame = 138;
                                        Extra[num20].Mode = 70;
                                    }
                                    if (randomnumber == 2 || randomnumber == 3)
                                    {
                                        Texture[num22].frame = 146;
                                        Extra[num20].Mode = 71;
                                    }
                                    if (randomnumber == 4 || randomnumber == 5)
                                    {
                                        Texture[num22].frame = 154;
                                        Extra[num20].Mode = 72;
                                    }
                                    if (randomnumber == 6)
                                    {
                                        Texture[num22].frame = 222;
                                        Extra[num20].Mode = 73;
                                    }
                                    if (randomnumber == 7)
                                    {
                                        Texture[num22].frame = 270;
                                        Extra[num20].Mode = 74;
                                    }
                                }
                            }
                            num22++;
                        }
                        if (sound == 1)
                        {
                            num3 = fabs(Object[num19].TranslateZ);
                            num5 = fabs(Object[num19].TranslateZ);
                            num24 = ((!(num3 > num5)) ? ((int)num5) : ((int)num3));
                            if (num24 <= 1000)
                            {
                                IDirectSoundBuffer_Play(DSndBuf[46 + excfifo], 0, 0, 0);
                                if (++excfifo > 3)
                                {
                                    excfifo = 0;
                                }
                            }
                            if (num24 >= 4000)
                            {
                                IDirectSoundBuffer_Play(DSndBuf[54 + exmfifo], 0, 0, 0);
                                if (++exmfifo > 5)
                                {
                                    exmfifo = 0;
                                }
                            }
                            if (num24 > 1000 && num24 < 4000)
                            {
                                IDirectSoundBuffer_Play(DSndBuf[50 + exffifo], 0, 0, 0);
                                if (++exffifo > 3)
                                {
                                    exffifo = 0;
                                }
                            }
                        }
                        if (num6 < 300.0f)
                        {
                            shakey = 2.0f;
                            damage -= 5;
                            if (sound == 1)
                            {
                                IDirectSoundBuffer_Play(DSndBuf[60], 0, 0, 0);
                                if (++exhfifo > 1)
                                {
                                    exhfifo = 0;
                                }
                            }
                        }
                    }
                }
            }
            if (num19 <= 495 && Object[num19].Visible == 0)
            {
                ExplodeF[num23].Visible = 0;
            }
            num23++;
        }
        num23 = 16;
        for (num19 = 472; num19 <= 479; num19++)
        {
            if (Object[num19].Visible == 1 && Extra[num19].Alive > 0)
            {
                if (ExplodeF[num23].Visible == 0)
                {
                    Texture[33 + num23].frame = 2;
                    ExplodeF[num23].Visible = 1;
                }
                ExplodeF[num23].TranslateX = Object[num19].TranslateX + Extra[num19].VectorX * 200.0f;
                ExplodeF[num23].TranslateY = Object[num19].TranslateY + Extra[num19].VectorY * 200.0f;
                ExplodeF[num23].TranslateZ = Object[num19].TranslateZ + Extra[num19].VectorZ * 200.0f;
                Object[num19].TranslateX += Extra[num19].VectorX * 280.0f;
                Object[num19].TranslateY += Extra[num19].VectorY * 280.0f;
                Object[num19].TranslateZ += Extra[num19].VectorZ * 280.0f;
                if (--Extra[num19].Alive == 0)
                {
                    Object[num19].Visible = 0;
                }
                if (fabs(Object[num19].TranslateX) > 25000.0f || fabs(Object[num19].TranslateZ) > 25000.0f || Object[num19].TranslateY > 10000.0f)
                {
                    Object[num19].Visible = 0;
                }
                else if (fabs(Object[num19].TranslateX) >= 15000.0f || fabs(Object[num19].TranslateZ) >= 15000.0f)
                {
                    if (Object[num19].TranslateY < 0.0f)
                    {
                        Object[num19].Visible = 0;
                    }
                }
                else
                {
                    hmapx = (int)((Object[num19].TranslateX + 15000.0f) * 0.05f);
                    hmapz = (int)((Object[num19].TranslateZ + 15000.0f) * 0.05f);
                    hdata = H(hmapx + hmapz * 1501);
                    num4 = (float)hdata * 8.0f;
                    num3 = Object[num19].TranslateX;
                    num5 = Object[num19].TranslateZ;
                    if (Object[num19].TranslateY < num4)
                    {
                        Object[num19].Visible = 0;
                        num6 = sqrt(num3 * num3 + num5 * num5);
                        ExplodeV[explodevfifo].Visible = 1;
                        ExplodeV[explodevfifo].TranslateX = num3;
                        ExplodeV[explodevfifo].TranslateY = num4;
                        ExplodeV[explodevfifo].TranslateZ = num5;
                        Texture[25 + explodevfifo].frame = 0;
                        if (++explodevfifo > 7)
                        {
                            explodevfifo = 0;
                        }
                        if (num6 > 400.0f)
                        {
                            for (num20 = 0; num20 < 6; num20++)
                            {
                                SmokeB[smokebfifo].Visible = 1;
                                SmokeB[smokebfifo].TranslateY = num4;
                                num18 = ((float)rand() - 16384.0f) * 0.004f;
                                SmokeB[smokebfifo].TranslateX = num3 + num18;
                                num18 = ((float)rand() - 16384.0f) * 0.004f;
                                SmokeB[smokebfifo].TranslateZ = num5 + num18;
                                SmokeB[smokebfifo].TranslateXInc = ((float)rand() - 16384.0f) * 0.004f;
                                SmokeB[smokebfifo].TranslateZInc = ((float)rand() - 16384.0f) * 0.004f;
                                SmokeB[smokebfifo].TranslateYInc = (float)rand() * 0.003f;
                                SmokeB[smokebfifo].Shade = 1.0f;
                                smokecountb[smokebfifo] = 0;
                                if (++smokebfifo > 155)
                                {
                                    smokebfifo = 120;
                                }
                            }
                        }
                        num22 = 85;
                        for (num20 = 358; num20 <= 453; num20++)
                        {
                            if (Object[num20].Visible == 1 && Extra[num20].Mode >= 2 && Extra[num20].Mode <= 41)
                            {
                                num10 = Object[num20].TranslateX - num3;
                                num12 = Object[num20].TranslateZ - num5;
                                num6 = sqrt(num10 * num10 + num12 * num12);
                                if (num6 < 500.0f)
                                {
                                    percentage--;
                                    Extra[num20].TranslateX = num10 * 0.05f;
                                    Extra[num20].TranslateZ = num12 * 0.05f;
                                    Extra[num20].TranslateY = (float)rand() * 0.0005f + 20.0f;
                                    Object[num20].RotateZ = 0.0f;
                                    Object[num20].RotateZInc = ((float)rand() - 16384.0f) * 0.0005f;
                                    randomnumber = rand() >> 12;
                                    if (randomnumber == 0 || randomnumber == 1)
                                    {
                                        Texture[num22].frame = 138;
                                        Extra[num20].Mode = 70;
                                    }
                                    if (randomnumber == 2 || randomnumber == 3)
                                    {
                                        Texture[num22].frame = 146;
                                        Extra[num20].Mode = 71;
                                    }
                                    if (randomnumber == 4 || randomnumber == 5)
                                    {
                                        Texture[num22].frame = 154;
                                        Extra[num20].Mode = 72;
                                    }
                                    if (randomnumber == 6)
                                    {
                                        Texture[num22].frame = 222;
                                        Extra[num20].Mode = 73;
                                    }
                                    if (randomnumber == 7)
                                    {
                                        Texture[num22].frame = 270;
                                        Extra[num20].Mode = 74;
                                    }
                                }
                            }
                            num22++;
                        }
                        if (sound == 1)
                        {
                            num3 = fabs(Object[num19].TranslateZ);
                            num5 = fabs(Object[num19].TranslateZ);
                            num24 = ((!(num3 > num5)) ? ((int)num5) : ((int)num3));
                            if (num24 <= 1000)
                            {
                                IDirectSoundBuffer_Play(DSndBuf[46 + excfifo], 0, 0, 0);
                                if (++excfifo > 3)
                                {
                                    excfifo = 0;
                                }
                            }
                            if (num24 >= 4000)
                            {
                                IDirectSoundBuffer_Play(DSndBuf[54 + exmfifo], 0, 0, 0);
                                if (++exmfifo > 5)
                                {
                                    exmfifo = 0;
                                }
                            }
                            if (num24 > 1000 && num24 < 4000)
                            {
                                IDirectSoundBuffer_Play(DSndBuf[50 + exffifo], 0, 0, 0);
                                if (++exffifo > 3)
                                {
                                    exffifo = 0;
                                }
                            }
                        }
                    }
                    num3 = Object[num19].TranslateX;
                    num4 = Object[num19].TranslateY - 800.0f;
                    num5 = Object[num19].TranslateZ;
                    num6 = sqrt(num3 * num3 + num4 * num4 + num5 * num5);
                    if (num6 < 300.0f)
                    {
                        Object[num19].Visible = 0;
                        shakey = 2.0f;
                        damage -= 5;
                        if (sound == 1)
                        {
                            IDirectSoundBuffer_Play(DSndBuf[60], 0, 0, 0);
                            if (++exhfifo > 1)
                            {
                                exhfifo = 0;
                            }
                        }
                    }
                }
            }
            if (Object[num19].Visible == 0)
            {
                ExplodeF[num23].Visible = 0;
            }
            num23++;
        }
        for (num19 = 0; num19 <= 7; num19++)
        {
            if (Grenade[num19].Visible != 1)
            {
                continue;
            }
            Grenade[num19].TranslateYInc--;
            Grenade[num19].TranslateX += Grenade[num19].TranslateXInc;
            Grenade[num19].TranslateY += Grenade[num19].TranslateYInc;
            Grenade[num19].TranslateZ += Grenade[num19].TranslateZInc;
            num3 = Grenade[num19].TranslateX;
            num4 = Grenade[num19].TranslateY - 800.0f;
            num5 = Grenade[num19].TranslateZ;
            num6 = sqrt(num3 * num3 + num4 * num4 + num5 * num5);
            if (num6 < 200.0f)
            {
                Grenade[num19].Visible = 0;
                shakey = 2.0f;
                damage -= 5;
                if (sound == 1)
                {
                    IDirectSoundBuffer_Play(DSndBuf[60], 0, 0, 0);
                    if (++exhfifo > 1)
                    {
                        exhfifo = 0;
                    }
                }
                continue;
            }
            hmapx = (int)((num3 + 15000.0f) * 0.05f);
            hmapz = (int)((num5 + 15000.0f) * 0.05f);
            hdata = H(hmapx + hmapz * 1501);
            num11 = (float)hdata * 8.0f;
            if (num4 + 800.0f < num11)
            {
                Grenade[num19].Visible = 0;
                ExplodeF[explodeffifo].Visible = 1;
                ExplodeF[explodeffifo].TranslateX = num3;
                ExplodeF[explodeffifo].TranslateY = num11;
                ExplodeF[explodeffifo].TranslateZ = num5;
                ExplodeF[explodeffifo].ScaleX = 4.0f;
                ExplodeF[explodeffifo].ScaleY = 4.0f;
                Texture[33 + explodeffifo].frame = 0;
                if (++explodeffifo > 7)
                {
                    explodeffifo = 0;
                }
            }
        }
        for (num19 = 0; num19 <= 3; num19++)
        {
            if (Flare[num19].Visible != 1)
            {
                continue;
            }
            num13 = Flare[num19].TranslateX;
            num14 = Flare[num19].TranslateY;
            num15 = Flare[num19].TranslateZ;
            num3 = num13 + Flare[num19].TranslateXInc;
            num4 = num14 + Flare[num19].TranslateYInc;
            num5 = num15 + Flare[num19].TranslateZInc;
            Flare[num19].TranslateX = num3;
            Flare[num19].TranslateY = num4;
            Flare[num19].TranslateZ = num5;
            num7 = Flare[num19].TranslateXInc / flarespeed;
            num8 = Flare[num19].TranslateYInc / flarespeed;
            num9 = Flare[num19].TranslateZInc / flarespeed;
            if (Flare[num19].TranslateYInc >= 0.0f)
            {
                Flare[num19].TranslateYInc -= 2.0f;
            }
            if (++flarecount[num19] > 20 && Flare[num19].TranslateYInc < 0.0f)
            {
                Flare[num19].ScaleX = 15.0f;
                Flare[num19].ScaleY = 15.0f;
                Flare[num19].TranslateXInc = 0.0f;
                Flare[num19].TranslateZInc = 0.0f;
                Flare[num19].TranslateYInc = -7.5f;
                if (num4 > 4000.0f)
                {
                    Flare[num19].TranslateYInc = -20.0f;
                }
                Object[num19 + 2].Visible = 1;
                Object[num19 + 2].TranslateX = num3;
                Object[num19 + 2].TranslateY = num4;
                Object[num19 + 2].TranslateZ = num5;
            }
            if (fabs(num3) >= 15000.0f || fabs(num5) >= 15000.0f)
            {
                if (num4 < 0.0f)
                {
                    Flare[num19].Visible = 0;
                    Object[num19 + 2].Visible = 0;
                }
                continue;
            }
            hmapx = (int)((num3 + 15000.0f) * 0.05f);
            hmapz = (int)((num5 + 15000.0f) * 0.05f);
            hdata = H(hmapx + hmapz * 1501);
            num17 = (float)hdata * 8.0f;
            if (num4 < num17)
            {
                Flare[num19].Visible = 0;
                Object[num19 + 2].Visible = 0;
            }
        }
        if (craash != 0)
        {
            num3 = Object[craash].TranslateX;
            num5 = Object[craash].TranslateZ;
            craash = 0;
            for (num19 = 358; num19 <= 453; num19++)
            {
                num22 = Extra[num19].Mode;
                if (Object[num19].Visible != 1)
                {
                    continue;
                }
                num7 = Object[num19].TranslateX - num3;
                num9 = Object[num19].TranslateZ - num5;
                num6 = sqrt(num7 * num7 + num9 * num9);
                if (!(num6 < 600.0f) || num22 <= 0 || num22 > 41)
                {
                    continue;
                }
                if (num22 == 30 || num22 == 38)
                {
                    Object[num19].Visible = 0;
                    percentage--;
                    continue;
                }
                Extra[num19].Fire = firefifo;
                Fire[firefifo].Visible = 1;
                Fire[firefifo].ScaleX = 0.25f;
                Fire[firefifo].ScaleY = 0.5f;
                Texture[73 + firefifo].frame = rand() >> 10;
                if (num22 >= 21 && num22 <= 26)
                {
                    if (num22 == 21 || num22 == 23 || num22 == 25)
                    {
                        Extra[num19].Mode = 50;
                    }
                    if (num22 == 22 || num22 == 24 || num22 == 26)
                    {
                        Extra[num19].Mode = 53;
                    }
                }
                else
                {
                    Extra[num19].Mode = 56;
                }
                if (++firefifo > 11)
                {
                    firefifo = 0;
                }
            }
        }
        if (damage > 100)
        {
            damage = 100;
        }
        if (bullets > 500)
        {
            bullets = 500;
        }
        if (rounds > 20)
        {
            rounds = 20;
        }
        if (missiles > 20)
        {
            missiles = 20;
        }
        if (daytime == 0)
        {
            num25 = 4;
            for (num20 = 10; num20 <= 18; num20++)
            {
                Object[num20].LightMask = 0;
            }
            for (num20 = 37; num20 <= 217; num20++)
            {
                Object[num20].LightMask = 0;
            }
            for (num20 = 294; num20 <= 357; num20++)
            {
                Object[num20].LightMask = 0;
            }
            for (num20 = 454; num20 <= 469; num20++)
            {
                Object[num20].LightMask = 0;
            }
            for (num20 = 470; num20 <= 479; num20++)
            {
                Object[num20].LightMask = 0;
            }
            Object[534].LightMask = 0;
            Object[532].LightMask = 0;
            for (num19 = 2; num19 <= 5; num19++)
            {
                if (Object[num19].Visible == 1)
                {
                    num3 = Object[num19].TranslateX;
                    num5 = Object[num19].TranslateZ;
                    if (Object[num19].Visible == 1)
                    {
                        if (num3 < 0.0f && num5 < 0.0f)
                        {
                            Object[10].LightMask |= num25;
                        }
                        if (num3 > -10000.0f && num3 < 10000.0f && num5 < 0.0f)
                        {
                            Object[11].LightMask |= num25;
                        }
                        if (num3 > 0.0f && num5 < 0.0f)
                        {
                            Object[12].LightMask |= num25;
                        }
                        if (num3 < 0.0f && num5 > -10000.0f && num5 < 10000.0f)
                        {
                            Object[13].LightMask |= num25;
                        }
                        if (num3 > -10000.0f && num3 < 10000.0f && num5 > -10000.0f && num5 < 10000.0f)
                        {
                            Object[14].LightMask |= num25;
                        }
                        if (num3 > 0.0f && num5 > -10000.0f && num5 < 10000.0f)
                        {
                            Object[15].LightMask |= num25;
                        }
                        if (num3 < 0.0f && num5 > 0.0f)
                        {
                            Object[16].LightMask |= num25;
                        }
                        if (num3 > -10000.0f && num3 < 10000.0f && num5 > 0.0f)
                        {
                            Object[17].LightMask |= num25;
                        }
                        if (num3 > 0.0f && num5 > 0.0f)
                        {
                            Object[18].LightMask |= num25;
                        }
                    }
                    for (num20 = 37; num20 <= 48; num20++)
                    {
                        if (Object[num20].Visible == 1)
                        {
                            num7 = Object[num20].TranslateX - num3;
                            num9 = Object[num20].TranslateZ - num5;
                            num6 = sqrt(num7 * num7 + num9 * num9);
                            if (num6 < 5288.0f)
                            {
                                Object[num20].LightMask |= num25;
                                Object[num20 + 12].LightMask |= num25;
                                Object[num20 + 24].LightMask |= num25;
                            }
                        }
                    }
                    for (num20 = 73; num20 <= 84; num20++)
                    {
                        if (Object[num20].Visible != 1)
                        {
                            continue;
                        }
                        num7 = Object[num20].TranslateX - num3;
                        num9 = Object[num20].TranslateZ - num5;
                        num6 = sqrt(num7 * num7 + num9 * num9);
                        if (num6 < 5268.0f)
                        {
                            Object[num20].LightMask |= num25;
                            Object[num20 + 12].LightMask |= num25;
                            if (num20 >= 77)
                            {
                                Object[num20 + 20].LightMask |= num25;
                                Object[num20 + 28].LightMask |= num25;
                            }
                            if (num20 > 81)
                            {
                                Object[num20 + 32].LightMask |= num25;
                            }
                        }
                    }
                    for (num20 = 142; num20 <= 153; num20++)
                    {
                        if (Object[num20].Visible == 1)
                        {
                            num7 = Object[num20].TranslateX - num3;
                            num9 = Object[num20].TranslateZ - num5;
                            num6 = sqrt(num7 * num7 + num9 * num9);
                            if (num6 < 5590.0f)
                            {
                                Object[num20].LightMask |= num25;
                            }
                        }
                    }
                    for (num20 = 178; num20 <= 185; num20++)
                    {
                        if (Object[num20].Visible == 1)
                        {
                            num7 = Object[num20].TranslateX - num3;
                            num9 = Object[num20].TranslateZ - num5;
                            num6 = sqrt(num7 * num7 + num9 * num9);
                            if (num6 < 5933.0f)
                            {
                                Object[num20].LightMask |= num25;
                                Object[num20 + 8].LightMask |= num25;
                            }
                        }
                    }
                    for (num20 = 210; num20 <= 217; num20++)
                    {
                        if (Object[num20].Visible == 1)
                        {
                            num7 = Object[num20].TranslateX - num3;
                            num9 = Object[num20].TranslateZ - num5;
                            num6 = sqrt(num7 * num7 + num9 * num9);
                            if (num6 < 6270.0f)
                            {
                                Object[num20].LightMask |= num25;
                            }
                        }
                    }
                    for (num20 = 117; num20 <= 132; num20++)
                    {
                        if (Object[num20].Visible == 1)
                        {
                            num7 = Object[num20].TranslateX - num3;
                            num9 = Object[num20].TranslateZ - num5;
                            num6 = sqrt(num7 * num7 + num9 * num9);
                            if (num6 < 5670.0f)
                            {
                                Object[num20].LightMask |= num25;
                            }
                        }
                    }
                    for (num20 = 133; num20 <= 141; num20++)
                    {
                        if (Object[num20].Visible == 1)
                        {
                            num7 = Object[num20].TranslateX - num3;
                            num9 = Object[num20].TranslateZ - num5;
                            num6 = sqrt(num7 * num7 + num9 * num9);
                            if (num6 < 6100.0f)
                            {
                                Object[num20].LightMask |= num25;
                            }
                        }
                    }
                    for (num20 = 294; num20 <= 357; num20++)
                    {
                        if (Object[num20].Visible == 1)
                        {
                            num7 = Object[num20].TranslateX - num3;
                            num9 = Object[num20].TranslateZ - num5;
                            num6 = sqrt(num7 * num7 + num9 * num9);
                            if (num6 < 5130.0f)
                            {
                                Object[num20].LightMask |= num25;
                            }
                        }
                    }
                    for (num20 = 454; num20 <= 469; num20++)
                    {
                        if (Object[num20].Visible == 1)
                        {
                            num7 = Object[num20].TranslateX - num3;
                            num9 = Object[num20].TranslateZ - num5;
                            num6 = sqrt(num7 * num7 + num9 * num9);
                            if (num6 < 5300.0f)
                            {
                                Object[num20].LightMask |= num25;
                            }
                        }
                    }
                    for (num20 = 470; num20 <= 479; num20++)
                    {
                        if (Object[num20].Visible == 1)
                        {
                            num7 = Object[num20].TranslateX - num3;
                            num9 = Object[num20].TranslateZ - num5;
                            num6 = sqrt(num7 * num7 + num9 * num9);
                            if (num6 < 5144.0f)
                            {
                                Object[num20].LightMask |= num25;
                            }
                        }
                    }
                    Object[534].LightMask |= num25;
                    Object[532].LightMask |= num25;
                }
                num25 <<= 1;
            }
            if (Object[1].Visible == 1)
            {
                for (num19 = 10; num19 <= 18; num19++)
                {
                    Object[num19].LightMask |= 2;
                }
                for (num19 = 37; num19 <= 48; num19++)
                {
                    Object[num19].LightMask |= 2;
                    Object[num19 + 12].LightMask |= 2;
                    Object[num19 + 24].LightMask |= 2;
                }
                for (num19 = 73; num19 <= 84; num19++)
                {
                    Object[num19].LightMask |= 2;
                    Object[num19 + 12].LightMask |= 2;
                    if (num19 >= 77)
                    {
                        Object[num19 + 20].LightMask |= 2;
                        Object[num19 + 28].LightMask |= 2;
                    }
                    if (num19 > 81)
                    {
                        Object[num19 + 32].LightMask |= 2;
                    }
                }
                for (num19 = 142; num19 <= 153; num19++)
                {
                    Object[num19].LightMask |= 2;
                }
                for (num19 = 178; num19 <= 185; num19++)
                {
                    Object[num19].LightMask |= 2;
                    Object[num19 + 8].LightMask |= 2;
                }
                for (num19 = 210; num19 <= 217; num19++)
                {
                    Object[num19].LightMask |= 2;
                }
                for (num19 = 117; num19 <= 132; num19++)
                {
                    Object[num19].LightMask |= 2;
                }
                for (num19 = 133; num19 <= 141; num19++)
                {
                    Object[num19].LightMask |= 2;
                }
                for (num19 = 294; num19 <= 357; num19++)
                {
                    Object[num19].LightMask |= 2;
                }
                for (num19 = 454; num19 <= 469; num19++)
                {
                    Object[num19].LightMask |= 2;
                }
                for (num19 = 470; num19 <= 479; num19++)
                {
                    Object[num19].LightMask |= 2;
                }
                Object[534].LightMask |= 2;
            }
        }
        for (num19 = 0; Object[num19].Visible != -1; num19++)
        {
            if (Object[num19].Visible == 1)
            {
                resetobjectmatrix(num19);
                Object[num19].RotateX += Object[num19].RotateXInc;
                Object[num19].RotateY += Object[num19].RotateYInc;
                Object[num19].RotateZ += Object[num19].RotateZInc;
                if (Object[num19].RotateZ > 360.0f)
                {
                    Object[num19].RotateZ -= 360.0f;
                }
                if (Object[num19].RotateX > 360.0f)
                {
                    Object[num19].RotateX -= 360.0f;
                }
                if (Object[num19].RotateY > 360.0f)
                {
                    Object[num19].RotateY -= 360.0f;
                }
                if (Object[num19].RotateZ < -360.0f)
                {
                    Object[num19].RotateZ += 360.0f;
                }
                if (Object[num19].RotateX < -360.0f)
                {
                    Object[num19].RotateX += 360.0f;
                }
                if (Object[num19].RotateY < -360.0f)
                {
                    Object[num19].RotateY += 360.0f;
                }
                if (Object[num19].RotateZ != 0.0f)
                {
                    rotatez(num19);
                }
                if (Object[num19].RotateX != 0.0f)
                {
                    rotatex(num19);
                }
                if (Object[num19].RotateY != 0.0f)
                {
                    rotatey(num19);
                }
                Object[num19].Mat10 = Object[num19].TranslateX;
                Object[num19].Mat11 = Object[num19].TranslateY;
                Object[num19].Mat12 = Object[num19].TranslateZ;
                if (Object[num19].Parent != -1)
                {
                    concatmatrix(Object[num19].Parent, num19);
                }
            }
        }
        for (num19 = 21; num19 <= 22; num19++)
        {
            if (Extra[num19].Weapon != 1)
            {
                continue;
            }
            Extra[num19].Weapon = 0;
            Extra[num19].VectorX = -1.0f * Object[num19].Mat7;
            Extra[num19].VectorY = -1.0f * Object[num19].Mat8;
            Extra[num19].VectorZ = -1.0f * Object[num19].Mat9;
            Tracer[tracerfifo].Visible = 1;
            Tracer[tracerfifo].ScaleX = 1.5f;
            Tracer[tracerfifo].ScaleY = 1.5f;
            if (num19 == 21)
            {
                Tracer[tracerfifo].TranslateX = -30.0f * Object[num19].Mat1 + -220.0f * Object[num19].Mat7 + Object[19].Mat10 + Extra[num19].VectorX;
                Tracer[tracerfifo].TranslateY = -30.0f * Object[num19].Mat2 + -220.0f * Object[num19].Mat8 + Object[19].Mat11 + Extra[num19].VectorY;
                Tracer[tracerfifo].TranslateZ = -30.0f * Object[num19].Mat3 + -220.0f * Object[num19].Mat9 + Object[19].Mat12 + Extra[num19].VectorZ;
            }
            if (num19 == 22)
            {
                Tracer[tracerfifo].TranslateX = 30.0f * Object[num19].Mat1 + -220.0f * Object[num19].Mat7 + Object[19].Mat10 + Extra[num19].VectorX;
                Tracer[tracerfifo].TranslateY = 30.0f * Object[num19].Mat2 + -220.0f * Object[num19].Mat8 + Object[19].Mat11 + Extra[num19].VectorY;
                Tracer[tracerfifo].TranslateZ = 30.0f * Object[num19].Mat3 + -220.0f * Object[num19].Mat9 + Object[19].Mat12 + Extra[num19].VectorZ;
            }
            Tracer[tracerfifo].TranslateXInc = Extra[num19].VectorX * 500.0f;
            Tracer[tracerfifo].TranslateYInc = Extra[num19].VectorY * 500.0f;
            Tracer[tracerfifo].TranslateZInc = Extra[num19].VectorZ * 500.0f;
            ExplodeF[flashfifo].Visible = 1;
            ExplodeF[flashfifo].TranslateX = Tracer[tracerfifo].TranslateX;
            ExplodeF[flashfifo].TranslateY = Tracer[tracerfifo].TranslateY;
            ExplodeF[flashfifo].TranslateZ = Tracer[tracerfifo].TranslateZ;
            ExplodeF[flashfifo].ScaleX = 0.15f;
            ExplodeF[flashfifo].ScaleY = 0.15f;
            Texture[33 + flashfifo].frame = 0;
            if (++flashfifo > 15)
            {
                flashfifo = 8;
            }
            if (++tracerfifo > 79)
            {
                tracerfifo = 0;
            }
            if (cheat == 0 && --bullets < 0)
            {
                bullets = 0;
            }
            if (sound == 1)
            {
                IDirectSoundBuffer_Play(DSndBuf[aafifo], 0, 0, 0);
                if (++aafifo > 9)
                {
                    aafifo = 0;
                }
            }
        }
        if (Extra[23].Weapon == 1)
        {
            Extra[23].Weapon = 0;
            Extra[23].VectorX = -1.0f * Object[23].Mat7;
            Extra[23].VectorY = -1.0f * Object[23].Mat8;
            Extra[23].VectorZ = -1.0f * Object[23].Mat9;
            Tracer[tracerfifo].Visible = 1;
            Tracer[tracerfifo].ScaleX = 1.5f;
            Tracer[tracerfifo].ScaleY = 1.5f;
            Tracer[tracerfifo].TranslateX = 8.0f * Object[23].Mat1 + -80.0f * Object[23].Mat7 + Object[19].Mat10 + Extra[23].VectorX;
            Tracer[tracerfifo].TranslateY = 8.0f * Object[23].Mat2 + -80.0f * Object[23].Mat8 + Object[19].Mat11 + Extra[23].VectorY;
            Tracer[tracerfifo].TranslateZ = 8.0f * Object[23].Mat3 + -80.0f * Object[23].Mat9 + Object[19].Mat12 + Extra[23].VectorZ;
            Tracer[tracerfifo].TranslateXInc = Extra[23].VectorX * 500.0f;
            Tracer[tracerfifo].TranslateYInc = Extra[23].VectorY * 500.0f;
            Tracer[tracerfifo].TranslateZInc = Extra[23].VectorZ * 500.0f;
            ExplodeF[flashfifo].Visible = 1;
            ExplodeF[flashfifo].TranslateX = Tracer[tracerfifo].TranslateX;
            ExplodeF[flashfifo].TranslateY = Tracer[tracerfifo].TranslateY + 10.0f;
            ExplodeF[flashfifo].TranslateZ = Tracer[tracerfifo].TranslateZ;
            ExplodeF[flashfifo].ScaleX = 0.15f;
            ExplodeF[flashfifo].ScaleY = 0.15f;
            Texture[33 + flashfifo].frame = 0;
            if (++flashfifo > 15)
            {
                flashfifo = 8;
            }
            if (++tracerfifo > 79)
            {
                tracerfifo = 0;
            }
            num17 = cameray * (3.14159265f / 180.0f);
            num3 = cos(num17) * 16384.0f;
            num5 = (0.0f - sin(num17)) * 16384.0f;
            num4 = rand();
            num17 = 6.0f / sqrt(num3 * num3 + num4 * num4 + num5 * num5);
            num3 *= num17;
            num4 *= num17;
            num5 *= num17;
            if (++mshellfifo > 34)
            {
                mshellfifo = 29;
            }
            Extra[mshellfifo].TranslateX = num3;
            Extra[mshellfifo].TranslateY = num4;
            Extra[mshellfifo].TranslateZ = num5;
            Object[mshellfifo].Visible = 1;
            Object[mshellfifo].TranslateX = Extra[23].VectorX * 45.0f + num3 * 2.0f;
            Object[mshellfifo].TranslateY = Extra[23].VectorY * 45.0f + 810.0f;
            Object[mshellfifo].TranslateZ = Extra[23].VectorZ * 45.0f + num5 * 2.0f;
            Object[mshellfifo].RotateXInc = rand() - 16384 >> 10;
            Object[mshellfifo].RotateYInc = rand() - 16384 >> 10;
            Object[mshellfifo].RotateZInc = rand() - 16384 >> 10;
            if (cheat == 0 && --bullets < 0)
            {
                bullets = 0;
            }
            if (sound == 1)
            {
                IDirectSoundBuffer_Play(DSndBuf[10 + mgfifo], 0, 0, 0);
                if (++mgfifo > 9)
                {
                    mgfifo = 0;
                }
            }
        }
        if (Extra[25].Weapon == 1)
        {
            Extra[25].Weapon = 0;
            Extra[25].VectorX = -1.0f * Object[25].Mat7;
            Extra[25].VectorY = -1.0f * Object[25].Mat8;
            Extra[25].VectorZ = -1.0f * Object[25].Mat9;
            Tracer[tracerfifo].Visible = 1;
            Tracer[tracerfifo].ScaleX = 1.5f;
            Tracer[tracerfifo].ScaleY = 1.5f;
            Tracer[tracerfifo].TranslateX = 8.0f * Object[19].Mat1 + -80.0f * Object[25].Mat7 + Object[19].Mat10 + Extra[25].VectorX;
            Tracer[tracerfifo].TranslateY = 8.0f * Object[19].Mat2 + -80.0f * Object[25].Mat8 + Object[19].Mat11 + Extra[25].VectorY;
            Tracer[tracerfifo].TranslateZ = 8.0f * Object[19].Mat3 + -80.0f * Object[25].Mat9 + Object[19].Mat12 + Extra[25].VectorZ;
            Tracer[tracerfifo].TranslateXInc = Extra[25].VectorX * 500.0f;
            Tracer[tracerfifo].TranslateYInc = Extra[25].VectorY * 500.0f;
            Tracer[tracerfifo].TranslateZInc = Extra[25].VectorZ * 500.0f;
            ExplodeF[flashfifo].Visible = 1;
            ExplodeF[flashfifo].TranslateX = Tracer[tracerfifo].TranslateX;
            ExplodeF[flashfifo].TranslateY = Tracer[tracerfifo].TranslateY + 10.0f;
            ExplodeF[flashfifo].TranslateZ = Tracer[tracerfifo].TranslateZ;
            ExplodeF[flashfifo].ScaleX = 0.15f;
            ExplodeF[flashfifo].ScaleY = 0.15f;
            Texture[33 + flashfifo].frame = 0;
            if (++flashfifo > 15)
            {
                flashfifo = 8;
            }
            if (++tracerfifo > 79)
            {
                tracerfifo = 0;
            }
            num17 = cameray * (3.14159265f / 180.0f);
            num3 = cos(num17) * 16384.0f;
            num5 = (0.0f - sin(num17)) * 16384.0f;
            num4 = rand();
            num17 = 6.0f / sqrt(num3 * num3 + num4 * num4 + num5 * num5);
            num3 *= num17;
            num4 *= num17;
            num5 *= num17;
            if (++mshellfifo > 34)
            {
                mshellfifo = 29;
            }
            Extra[mshellfifo].TranslateX = num3;
            Extra[mshellfifo].TranslateY = num4;
            Extra[mshellfifo].TranslateZ = num5;
            Object[mshellfifo].Visible = 1;
            Object[mshellfifo].TranslateX = Extra[25].VectorX * 45.0f + num3 * 2.0f;
            Object[mshellfifo].TranslateY = Extra[25].VectorY * 45.0f + 810.0f;
            Object[mshellfifo].TranslateZ = Extra[25].VectorZ * 45.0f + num5 * 2.0f;
            Object[mshellfifo].RotateXInc = rand() - 16384 >> 10;
            Object[mshellfifo].RotateYInc = rand() - 16384 >> 10;
            Object[mshellfifo].RotateZInc = rand() - 16384 >> 10;
            if (cheat == 0 && --bullets < 0)
            {
                bullets = 0;
            }
            if (sound == 1)
            {
                IDirectSoundBuffer_Play(DSndBuf[10 + mgfifo], 0, 0, 0);
                if (++mgfifo > 9)
                {
                    mgfifo = 0;
                }
            }
        }
        if (Extra[24].Weapon == 1)
        {
            Extra[24].Weapon = 0;
            Extra[24].VectorX = -1.0f * Object[24].Mat7;
            Extra[24].VectorY = -1.0f * Object[24].Mat8;
            Extra[24].VectorZ = -1.0f * Object[24].Mat9;
            Projectile[projfifo].Visible = 1;
            Projectile[projfifo].TranslateX = -265.0f * Object[24].Mat7 + Object[19].Mat10 + Extra[24].VectorX;
            Projectile[projfifo].TranslateY = -265.0f * Object[24].Mat8 + Object[19].Mat11 + Extra[24].VectorY;
            Projectile[projfifo].TranslateZ = -265.0f * Object[24].Mat9 + Object[19].Mat12 + Extra[24].VectorZ;
            Projectile[projfifo].TranslateXInc = Extra[24].VectorX * 400.0f;
            Projectile[projfifo].TranslateYInc = Extra[24].VectorY * 400.0f;
            Projectile[projfifo].TranslateZInc = Extra[24].VectorZ * 400.0f;
            ExplodeF[flashfifo].Visible = 1;
            ExplodeF[flashfifo].TranslateX = Projectile[projfifo].TranslateX;
            ExplodeF[flashfifo].TranslateY = Projectile[projfifo].TranslateY + 10.0f;
            ExplodeF[flashfifo].TranslateZ = Projectile[projfifo].TranslateZ;
            ExplodeF[flashfifo].ScaleX = 0.6f;
            ExplodeF[flashfifo].ScaleY = 0.6f;
            Texture[33 + flashfifo].frame = 0;
            if (++flashfifo > 15)
            {
                flashfifo = 8;
            }
            if (++projfifo > 5)
            {
                projfifo = 0;
            }
            if (cheat == 0 && --rounds < 0)
            {
                rounds = 0;
            }
            if (sound == 1)
            {
                IDirectSoundBuffer_Play(DSndBuf[42 + ccfifo], 0, 0, 0);
                if (++ccfifo > 1)
                {
                    ccfifo = 0;
                }
            }
        }
        if (Extra[26].Weapon == 1)
        {
            Extra[26].Weapon = 0;
            Extra[26].VectorX = -1.0f * Object[26].Mat7;
            Extra[26].VectorY = -1.0f * Object[26].Mat8;
            Extra[26].VectorZ = -1.0f * Object[26].Mat9;
            Tracer[tracerfifo].Visible = 1;
            Tracer[tracerfifo].ScaleX = 1.5f;
            Tracer[tracerfifo].ScaleY = 1.5f;
            Tracer[tracerfifo].TranslateX = 5.0f * Object[26].Mat1 + -100.0f * Object[26].Mat7 + Object[19].Mat10 + Extra[26].VectorX;
            Tracer[tracerfifo].TranslateY = 5.0f * Object[26].Mat2 + -100.0f * Object[26].Mat8 + Object[19].Mat11 + Extra[26].VectorY;
            Tracer[tracerfifo].TranslateZ = 5.0f * Object[26].Mat3 + -100.0f * Object[26].Mat9 + Object[19].Mat12 + Extra[26].VectorZ;
            Tracer[tracerfifo].TranslateXInc = Extra[26].VectorX * 400.0f;
            Tracer[tracerfifo].TranslateYInc = Extra[26].VectorY * 400.0f;
            Tracer[tracerfifo].TranslateZInc = Extra[26].VectorZ * 400.0f;
            ExplodeF[flashfifo].Visible = 1;
            ExplodeF[flashfifo].TranslateX = Tracer[tracerfifo].TranslateX;
            ExplodeF[flashfifo].TranslateY = Tracer[tracerfifo].TranslateY + 4.0f;
            ExplodeF[flashfifo].TranslateZ = Tracer[tracerfifo].TranslateZ;
            ExplodeF[flashfifo].ScaleX = 0.25f;
            ExplodeF[flashfifo].ScaleY = 0.25f;
            Texture[33 + flashfifo].frame = 0;
            if (++flashfifo > 15)
            {
                flashfifo = 8;
            }
            if (++tracerfifo > 79)
            {
                tracerfifo = 0;
            }
            num17 = cameray * (3.14159265f / 180.0f);
            num3 = cos(num17) * 16384.0f;
            num5 = (0.0f - sin(num17)) * 16384.0f;
            num4 = rand();
            num17 = 6.0f / sqrt(num3 * num3 + num4 * num4 + num5 * num5);
            num3 *= num17;
            num4 *= num17;
            num5 *= num17;
            if (++pshellfifo > 35)
            {
                pshellfifo = 36;
            }
            Extra[pshellfifo].TranslateX = num3;
            Extra[pshellfifo].TranslateY = num4;
            Extra[pshellfifo].TranslateZ = num5;
            Object[pshellfifo].Visible = 1;
            Object[pshellfifo].TranslateX = Extra[26].VectorX * 90.0f + num3 * 2.0f;
            Object[pshellfifo].TranslateY = Extra[26].VectorY * 90.0f + 800.0f;
            Object[pshellfifo].TranslateZ = Extra[26].VectorZ * 90.0f + num5 * 2.0f;
            Object[pshellfifo].RotateXInc = rand() - 16384 >> 9;
            Object[pshellfifo].RotateYInc = rand() - 16384 >> 9;
            Object[pshellfifo].RotateZInc = rand() - 16384 >> 9;
            if (--clip < 0)
            {
                clip = 0;
            }
            if (sound == 1)
            {
                IDirectSoundBuffer_Play(DSndBuf[34 + pistolfifo], 0, 0, 0);
                if (++pistolfifo > 1)
                {
                    pistolfifo = 0;
                }
            }
        }
        for (num19 = 470; num19 <= 471; num19++)
        {
            if (Extra[num19].Weapon != 1)
            {
                continue;
            }
            Extra[num19].Weapon = 0;
            Object[num19].Visible = 1;
            Extra[num19].Alive = 130;
            num20 = 19;
            Extra[num19].VectorX = -1.0f * Object[num20].Mat7;
            Extra[num19].VectorY = -1.0f * Object[num20].Mat8;
            Extra[num19].VectorZ = -1.0f * Object[num20].Mat9;
            Object[num19].RotateX = Object[num20].RotateX;
            Object[num19].RotateY = Object[num20].RotateY;
            if (num19 == 470)
            {
                Object[num19].TranslateX = -100.0f * Object[num20].Mat1;
                Object[num19].TranslateY = Object[num20].Mat11;
                Object[num19].TranslateZ = -100.0f * Object[num20].Mat3;
            }
            if (num19 == 471)
            {
                Object[num19].TranslateX = 100.0f * Object[num20].Mat1;
                Object[num19].TranslateY = Object[num20].Mat11;
                Object[num19].TranslateZ = 100.0f * Object[num20].Mat3;
            }
            if (cheat == 0 && --missiles < 0)
            {
                missiles = 0;
            }
            if (sound == 1)
            {
                IDirectSoundBuffer_Play(DSndBuf[40 + missilefifo], 0, 0, 0);
                if (++missilefifo > 1)
                {
                    missilefifo = 0;
                }
            }
        }
        if (Extra[28].Weapon == 1)
        {
            Extra[28].Weapon = 0;
            Flare[flarefifo].Visible = 1;
            Flare[flarefifo].ScaleX = 1.0f;
            Flare[flarefifo].ScaleY = 1.0f;
            Flare[flarefifo].TranslateX = Object[19].Mat10;
            Flare[flarefifo].TranslateY = Object[19].Mat11;
            Flare[flarefifo].TranslateZ = Object[19].Mat12;
            num17 = fabs(camerax);
            if (num17 < 60.0f)
            {
                flarespeed = 200.0f;
                Flare[flarefifo].TranslateXInc = -1.0f * Object[19].Mat7 * 200.0f;
                Flare[flarefifo].TranslateYInc = -1.0f * Object[19].Mat8 * 200.0f;
                Flare[flarefifo].TranslateZInc = -1.0f * Object[19].Mat9 * 200.0f;
            }
            else
            {
                num17 = 80.0f - num17;
                flarespeed = num17 * 10.0f;
                Flare[flarefifo].TranslateXInc = -1.0f * Object[19].Mat7 * flarespeed;
                Flare[flarefifo].TranslateYInc = -1.0f * Object[19].Mat8 * flarespeed;
                Flare[flarefifo].TranslateZInc = -1.0f * Object[19].Mat9 * flarespeed;
            }
            flarecount[flarefifo] = 0;
            if (++flarefifo > 3)
            {
                flarefifo = 0;
            }
            if (cheat == 0 && --flares < 0)
            {
                flares = 0;
            }
            if (sound == 1)
            {
                IDirectSoundBuffer_Play(DSndBuf[40 + missilefifo], 0, 0, 0);
                if (++missilefifo > 1)
                {
                    missilefifo = 0;
                }
            }
        }
        for (num19 = 61; num19 <= 72; num19++)
        {
            if (Extra[num19].Weapon != 1)
            {
                continue;
            }
            Extra[num19].Weapon = 0;
            Extra[num19].VectorX = -1.0f * Object[num19].Mat7;
            Extra[num19].VectorY = -1.0f * Object[num19].Mat8;
            Extra[num19].VectorZ = -1.0f * Object[num19].Mat9;
            Projectile[projfifo].Visible = 1;
            Projectile[projfifo].TranslateX = -240.0f * Object[num19].Mat7 + Object[num19].Mat10 + Extra[num19].VectorX;
            Projectile[projfifo].TranslateY = -240.0f * Object[num19].Mat8 + Object[num19].Mat11 + Extra[num19].VectorY;
            Projectile[projfifo].TranslateZ = -240.0f * Object[num19].Mat9 + Object[num19].Mat12 + Extra[num19].VectorZ;
            Projectile[projfifo].TranslateXInc = Extra[num19].VectorX * 500.0f;
            Projectile[projfifo].TranslateYInc = Extra[num19].VectorY * 500.0f;
            Projectile[projfifo].TranslateZInc = Extra[num19].VectorZ * 500.0f;
            ExplodeF[flashfifo].Visible = 1;
            ExplodeF[flashfifo].TranslateX = Projectile[projfifo].TranslateX;
            ExplodeF[flashfifo].TranslateY = Projectile[projfifo].TranslateY;
            ExplodeF[flashfifo].TranslateZ = Projectile[projfifo].TranslateZ;
            ExplodeF[flashfifo].ScaleX = 2.0f;
            ExplodeF[flashfifo].ScaleY = 2.0f;
            Texture[33 + flashfifo].frame = 0;
            if (++flashfifo > 15)
            {
                flashfifo = 8;
            }
            if (++projfifo > 5)
            {
                projfifo = 0;
            }
            if (sound == 1)
            {
                IDirectSoundBuffer_Play(DSndBuf[44 + cffifo], 0, 0, 0);
                if (++cffifo > 1)
                {
                    cffifo = 0;
                }
            }
        }
        for (num19 = 105; num19 < 109; num19++)
        {
            if (Extra[num19].Weapon == 1)
            {
                Extra[num19].Weapon = 0;
                Extra[num19].VectorX = -1.0f * Object[num19].Mat7;
                Extra[num19].VectorY = -1.0f * Object[num19].Mat8;
                Extra[num19].VectorZ = -1.0f * Object[num19].Mat9;
                Tracer[tracerfifo].Visible = 1;
                Tracer[tracerfifo].TranslateX = -200.0f * Object[num19].Mat7 + Object[num19].Mat10 + Extra[num19].VectorX;
                Tracer[tracerfifo].TranslateY = -200.0f * Object[num19].Mat8 + Object[num19].Mat11 + Extra[num19].VectorY;
                Tracer[tracerfifo].TranslateZ = -200.0f * Object[num19].Mat9 + Object[num19].Mat12 + Extra[num19].VectorZ;
                Tracer[tracerfifo].TranslateXInc = Extra[num19].VectorX * 500.0f;
                Tracer[tracerfifo].TranslateYInc = Extra[num19].VectorY * 500.0f;
                Tracer[tracerfifo].TranslateZInc = Extra[num19].VectorZ * 500.0f;
                if (++tracerfifo > 79)
                {
                    tracerfifo = 0;
                }
            }
        }
        num20 = 472;
        num22 = 81;
        for (num19 = 109; num19 <= 112; num19++)
        {
            if (Extra[num19].Weapon == 1)
            {
                Extra[num19].Weapon = 0;
                num21 = num20;
                if (Extra[num19 - 28].Ammo == 0)
                {
                    num21 = num20 + 4;
                }
                Object[num21].Parent = -1;
                Extra[num21].Alive = 130;
                Extra[num21].VectorX = -1.0f * Object[num19].Mat7;
                Extra[num21].VectorY = -1.0f * Object[num19].Mat8;
                Extra[num21].VectorZ = -1.0f * Object[num19].Mat9;
                Object[num21].RotateX = Object[num19].RotateX;
                Object[num21].RotateY = Object[num22].RotateY + Object[num22 + 20].RotateY;
                if (num21 == num20)
                {
                    Object[num21].TranslateX = -48.0f * Object[num19].Mat1 + 65.0f * Object[num19].Mat7 + Object[num19].Mat10;
                    Object[num21].TranslateY = -48.0f * Object[num19].Mat2 + 65.0f * Object[num19].Mat8 + Object[num19].Mat11;
                    Object[num21].TranslateZ = -48.0f * Object[num19].Mat3 + 65.0f * Object[num19].Mat9 + Object[num19].Mat12;
                }
                else
                {
                    Object[num21].TranslateX = 48.0f * Object[num19].Mat1 + 65.0f * Object[num19].Mat7 + Object[num19].Mat10;
                    Object[num21].TranslateY = 48.0f * Object[num19].Mat2 + 65.0f * Object[num19].Mat8 + Object[num19].Mat11;
                    Object[num21].TranslateZ = 48.0f * Object[num19].Mat3 + 65.0f * Object[num19].Mat9 + Object[num19].Mat12;
                }
            }
            num20++;
            num22++;
        }
        for (num19 = 117; num19 <= 141; num19++)
        {
            if (Extra[num19].Weapon == 1)
            {
                Extra[num19].Weapon = 0;
                Extra[num19].VectorX = -1.0f * Object[num19].Mat7;
                Extra[num19].VectorY = -1.0f * Object[num19].Mat8;
                Extra[num19].VectorZ = -1.0f * Object[num19].Mat9;
                Tracer[tracerfifo].Visible = 1;
                Tracer[tracerfifo].ScaleX = 1.5f;
                Tracer[tracerfifo].ScaleY = 1.5f;
                num3 = -50.0f * Object[num19].Mat4 + -800.0f * Object[num19].Mat7 + Object[num19].Mat10 + Extra[num19].VectorX;
                num4 = -50.0f * Object[num19].Mat5 + -800.0f * Object[num19].Mat8 + Object[num19].Mat11 + Extra[num19].VectorY;
                num5 = -50.0f * Object[num19].Mat6 + -800.0f * Object[num19].Mat9 + Object[num19].Mat12 + Extra[num19].VectorZ;
                Tracer[tracerfifo].TranslateX = num3;
                Tracer[tracerfifo].TranslateY = num4;
                Tracer[tracerfifo].TranslateZ = num5;
                num7 = Extra[num19].TranslateX + (float)(rand() >> 9) - 32.0f - num3;
                num8 = Extra[num19].TranslateY + (float)(rand() >> 9) - 32.0f - num4;
                num9 = Extra[num19].TranslateZ + (float)(rand() >> 9) - 32.0f - num5;
                num17 = 1.0f / sqrt(num7 * num7 + num8 * num8 + num9 * num9);
                Tracer[tracerfifo].TranslateXInc = num7 * num17 * 500.0f;
                Tracer[tracerfifo].TranslateYInc = num8 * num17 * 500.0f;
                Tracer[tracerfifo].TranslateZInc = num9 * num17 * 500.0f;
                if (++tracerfifo > 79)
                {
                    tracerfifo = 0;
                }
            }
            if (Extra[num19].Weapon == 2)
            {
                Extra[num19].Weapon = 0;
                num20 = 496 + bombfifo;
                Object[num20].Visible = 1;
                Extra[num20].Acceleration = 0.0f;
                Extra[num20].Velocity = Extra[num19].Velocity;
                Extra[num20].VectorX = -1.0f * Object[num19].Mat7;
                Extra[num20].VectorY = -1.0f * Object[num19].Mat8;
                Extra[num20].VectorZ = -1.0f * Object[num19].Mat9;
                Object[num20].RotateX = Object[num19].RotateX;
                Object[num20].RotateY = Object[num19].RotateY;
                if ((bombfifo & 1) == 1)
                {
                    Object[num20].TranslateX = -40.0f * Object[num19].Mat1 + Object[num19].Mat10;
                    Object[num20].TranslateY = -40.0f * Object[num19].Mat2 + Object[num19].Mat11;
                    Object[num20].TranslateZ = -40.0f * Object[num19].Mat3 + Object[num19].Mat12;
                }
                else
                {
                    Object[num20].TranslateX = 40.0f * Object[num19].Mat1 + Object[num19].Mat10;
                    Object[num20].TranslateY = 40.0f * Object[num19].Mat2 + Object[num19].Mat11;
                    Object[num20].TranslateZ = 40.0f * Object[num19].Mat3 + Object[num19].Mat12;
                }
                if (++bombfifo > 23)
                {
                    bombfifo = 0;
                }
            }
            if (Extra[num19].Weapon == 3 && --Extra[num19].Count == 0)
            {
                Extra[num19].Weapon = 0;
                craash = num19;
            }
        }
        for (num19 = 142; num19 <= 153; num19++)
        {
            if (Extra[num19].Weapon == 1)
            {
                Extra[num19].Weapon = 0;
                Extra[num19].VectorX = -1.0f * Object[num19].Mat7;
                Extra[num19].VectorY = -1.0f * Object[num19].Mat8;
                Extra[num19].VectorZ = -1.0f * Object[num19].Mat9;
                Tracer[tracerfifo].Visible = 1;
                Tracer[tracerfifo].ScaleX = 1.5f;
                Tracer[tracerfifo].ScaleY = 1.5f;
                num3 = -190.0f * Object[num19].Mat4 + -600.0f * Object[num19].Mat7 + Object[num19].Mat10 + Extra[num19].VectorX;
                num4 = -190.0f * Object[num19].Mat5 + -600.0f * Object[num19].Mat8 + Object[num19].Mat11 + Extra[num19].VectorY;
                num5 = -190.0f * Object[num19].Mat6 + -600.0f * Object[num19].Mat9 + Object[num19].Mat12 + Extra[num19].VectorZ;
                Tracer[tracerfifo].TranslateX = num3;
                Tracer[tracerfifo].TranslateY = num4;
                Tracer[tracerfifo].TranslateZ = num5;
                num7 = Extra[num19].TranslateX + (float)(rand() >> 8) - 64.0f - num3;
                num8 = Extra[num19].TranslateY + (float)(rand() >> 8) - 64.0f - num4;
                num9 = Extra[num19].TranslateZ + (float)(rand() >> 8) - 64.0f - num5;
                num17 = 1.0f / sqrt(num7 * num7 + num8 * num8 + num9 * num9);
                Tracer[tracerfifo].TranslateXInc = num7 * num17 * 500.0f;
                Tracer[tracerfifo].TranslateYInc = num8 * num17 * 500.0f;
                Tracer[tracerfifo].TranslateZInc = num9 * num17 * 500.0f;
                if (++tracerfifo > 79)
                {
                    tracerfifo = 0;
                }
            }
            if (Extra[num19].Weapon == 2)
            {
                Extra[num19].Weapon = 0;
                num20 = 480 + rocketfifo;
                Object[num20].Visible = 1;
                Extra[num20].Alive = 100;
                Extra[num20].VectorX = -1.0f * Object[num19].Mat7;
                Extra[num20].VectorY = -1.0f * Object[num19].Mat8;
                Extra[num20].VectorZ = -1.0f * Object[num19].Mat9;
                Object[num20].RotateX = Object[num19].RotateX;
                Object[num20].RotateY = Object[num19].RotateY;
                if ((rocketfifo & 1) == 1)
                {
                    Object[num20].TranslateX = -105.0f * Object[num19].Mat1 + -165.0f * Object[num19].Mat4 + Object[num19].Mat10;
                    Object[num20].TranslateY = -105.0f * Object[num19].Mat2 + -165.0f * Object[num19].Mat5 + Object[num19].Mat11;
                    Object[num20].TranslateZ = -105.0f * Object[num19].Mat3 + -165.0f * Object[num19].Mat6 + Object[num19].Mat12;
                }
                else
                {
                    Object[num20].TranslateX = 105.0f * Object[num19].Mat1 + -165.0f * Object[num19].Mat4 + Object[num19].Mat10;
                    Object[num20].TranslateY = 105.0f * Object[num19].Mat2 + -165.0f * Object[num19].Mat5 + Object[num19].Mat11;
                    Object[num20].TranslateZ = 105.0f * Object[num19].Mat3 + -165.0f * Object[num19].Mat6 + Object[num19].Mat12;
                }
                if (++rocketfifo > 11)
                {
                    rocketfifo = 0;
                }
            }
            if (Extra[num19].Weapon == 3 && --Extra[num19].Count == 0)
            {
                Extra[num19].Weapon = 0;
                craash = num19;
            }
        }
        for (num19 = 178; num19 <= 185; num19++)
        {
            if (Extra[num19].Weapon == 3 && --Extra[num19].Count == 0)
            {
                Extra[num19].Weapon = 0;
                craash = num19;
            }
        }
        for (num19 = 210; num19 <= 217; num19++)
        {
            if (Extra[num19].Weapon == 3 && --Extra[num19].Count == 0)
            {
                Extra[num19].Weapon = 0;
                craash = num19;
            }
        }
        for (num19 = 0; num19 < 120; num19++)
        {
            if (SmokeW[num19].Visible == 1)
            {
                SmokeW[num19].TranslateY -= 2.0f;
                SmokeW[num19].ScaleX += 0.015f;
                SmokeW[num19].ScaleY += 0.015f;
                if (daytime == 1)
                {
                    SmokeW[num19].Shade -= 0.016f;
                }
                else
                {
                    SmokeW[num19].Shade -= 0.004f;
                }
                if (++smokecountw[num19] > 59)
                {
                    SmokeW[num19].Visible = 0;
                }
            }
        }
        for (num19 = 0; num19 < 120; num19++)
        {
            if (SmokeB[num19].Visible == 1)
            {
                SmokeB[num19].ScaleX += 0.015f;
                SmokeB[num19].ScaleY += 0.015f;
                SmokeB[num19].Shade -= 0.016f;
                if (++smokecountb[num19] > 59)
                {
                    SmokeB[num19].Visible = 0;
                }
            }
        }
        for (num19 = 120; num19 < 156; num19++)
        {
            if (SmokeB[num19].Visible == 1)
            {
                SmokeB[num19].TranslateX += SmokeB[num19].TranslateXInc;
                SmokeB[num19].TranslateY += SmokeB[num19].TranslateYInc + 3.0f;
                SmokeB[num19].TranslateZ += SmokeB[num19].TranslateZInc;
                SmokeB[num19].TranslateXInc *= 0.75f;
                SmokeB[num19].TranslateYInc *= 0.85f;
                SmokeB[num19].TranslateZInc *= 0.75f;
                SmokeB[num19].Shade -= 0.02f;
                if (++smokecountb[num19] > 50)
                {
                    SmokeB[num19].Visible = 0;
                }
            }
        }
        num20 = 25;
        for (num19 = 0; num19 < 8; num19++)
        {
            if (ExplodeV[num19].Visible == 1)
            {
                Texture[num20].txtrsurf = SExplodeV[Texture[num20].frame];
                if (++Texture[num20].frame > 11)
                {
                    ExplodeV[num19].Visible = 0;
                }
            }
            num20++;
        }
        num20 = 33;
        for (num19 = 0; num19 < 8; num19++)
        {
            if (ExplodeF[num19].Visible == 1)
            {
                Texture[num20].txtrsurf = SExplodeF[Texture[num20].frame];
                if (++Texture[num20].frame > 15)
                {
                    ExplodeF[num19].Visible = 0;
                }
            }
            num20++;
        }
        num20 = 73;
        for (num19 = 0; num19 < 12; num19++)
        {
            if (Fire[num19].Visible == 1)
            {
                Texture[num20].txtrsurf = SFire[Texture[num20].frame];
                if (++Texture[num20].frame > 37)
                {
                    Texture[num20].frame = 0;
                }
            }
            num20++;
        }
        num20 = 219;
        for (num19 = 0; num19 < 8; num19++)
        {
            if (DirtHit[num19].Visible == 1)
            {
                Texture[num20].txtrsurf = SDirtHit[Texture[num20].frame];
                if (++Texture[num20].frame > 9)
                {
                    DirtHit[num19].Visible = 0;
                }
            }
            num20++;
        }
        num20 = 227;
        for (num19 = 0; num19 < 4; num19++)
        {
            if (Blood[num19].Visible == 1)
            {
                Texture[num20].txtrsurf = SBlood[Texture[num20].frame];
                if (++Texture[num20].frame > 9)
                {
                    Blood[num19].Visible = 0;
                }
            }
            num20++;
        }
        num20 = 41;
        for (num19 = 8; num19 < 16; num19++)
        {
            if (ExplodeF[num19].Visible == 1)
            {
                Texture[num20].txtrsurf = SExplodeF[Texture[num20].frame];
                if (++Texture[num20].frame > 4)
                {
                    ExplodeF[num19].Visible = 0;
                }
            }
            num20++;
        }
        num20 = 49;
        for (num19 = 16; num19 < 32; num19++)
        {
            if (ExplodeF[num19].Visible == 1)
            {
                Texture[num20].txtrsurf = SExplodeF[Texture[num20].frame];
                if (++Texture[num20].frame > 4)
                {
                    Texture[num20].frame = 0;
                }
            }
            num20++;
        }
        num20 = 65;
        for (num19 = 0; num19 < 8; num19++)
        {
            if (ExplodeA[num19].Visible == 1)
            {
                Texture[num20].txtrsurf = SExplodeA[Texture[num20].frame];
                if (++Texture[num20].frame > 31)
                {
                    ExplodeA[num19].Visible = 0;
                }
            }
            num20++;
        }
        num20 = 85;
        for (num19 = 358; num19 <= 453; num19++)
        {
            if (Object[num19].Visible == 1)
            {
                Texture[num20].txtrsurf = SSoldier[Texture[num20].frame];
            }
            num20++;
        }
        Object[522].RotateX = camerax;
        Object[522].RotateY = cameray;
        resetobjectmatrix(522);
        rotatex(522);
        rotatey(522);
        TransformPolys(Object[522].DataPtr, Object[522], Flare);
        resetobjectmatrix(522);
        Object[520].RotateX = camerax;
        Object[520].RotateY = cameray;
        resetobjectmatrix(520);
        rotatex(520);
        rotatey(520);
        TransformPolys(Object[520].DataPtr, Object[520], Tracer);
        resetobjectmatrix(520);
        Object[521].RotateX = camerax;
        Object[521].RotateY = cameray;
        resetobjectmatrix(521);
        rotatex(521);
        rotatey(521);
        TransformPolys(Object[521].DataPtr, Object[521], Projectile);
        resetobjectmatrix(521);
        Object[523].RotateX = camerax;
        Object[523].RotateY = cameray;
        resetobjectmatrix(523);
        rotatex(523);
        rotatey(523);
        TransformPolys(Object[523].DataPtr, Object[523], SmokeW);
        resetobjectmatrix(523);
        Object[524].RotateX = camerax;
        Object[524].RotateY = cameray;
        resetobjectmatrix(524);
        rotatex(524);
        rotatey(524);
        TransformPolys(Object[524].DataPtr, Object[524], SmokeB);
        resetobjectmatrix(524);
        Object[525].RotateX = camerax;
        Object[525].RotateY = cameray;
        resetobjectmatrix(525);
        rotatex(525);
        rotatey(525);
        TransformPolys(Object[525].DataPtr, Object[525], ExplodeV);
        resetobjectmatrix(525);
        Object[526].RotateX = camerax;
        Object[526].RotateY = cameray;
        resetobjectmatrix(526);
        rotatex(526);
        rotatey(526);
        TransformPolys(Object[526].DataPtr, Object[526], ExplodeF);
        resetobjectmatrix(526);
        Object[527].RotateX = camerax;
        Object[527].RotateY = cameray;
        resetobjectmatrix(527);
        rotatex(527);
        rotatey(527);
        TransformPolys(Object[527].DataPtr, Object[527], ExplodeA);
        resetobjectmatrix(527);
        Object[528].RotateY = cameray;
        resetobjectmatrix(528);
        rotatey(528);
        TransformPolys(Object[528].DataPtr, Object[528], Fire);
        resetobjectmatrix(528);
        Object[529].RotateX = camerax;
        Object[529].RotateY = cameray;
        resetobjectmatrix(529);
        rotatex(529);
        rotatey(529);
        TransformPolys(Object[529].DataPtr, Object[529], DirtHit);
        resetobjectmatrix(529);
        Object[530].RotateX = camerax;
        Object[530].RotateY = cameray;
        resetobjectmatrix(530);
        rotatex(530);
        rotatey(530);
        TransformPolys(Object[530].DataPtr, Object[530], Blood);
        resetobjectmatrix(530);
        Object[531].RotateX = camerax;
        Object[531].RotateY = cameray;
        resetobjectmatrix(531);
        rotatex(531);
        rotatey(531);
        TransformPolys(Object[531].DataPtr, Object[531], Grenade);
        resetobjectmatrix(531);
        ConcatenateViewMatrix();
        Render();
        for (num19 = 536; num19 < 649; num19++)
        {
            if (Object[num19].Visible == 1)
            {
                if (Object[num19].TranslateY < 0.0f)
                {
                    Object[num19].Visible = 0;
                    continue;
                }
                Extra[num19].TranslateX *= 0.98f;
                Extra[num19].TranslateZ *= 0.98f;
                Extra[num19].TranslateY -= 3.0f;
                Object[num19].TranslateX += Extra[num19].TranslateX;
                Object[num19].TranslateY += Extra[num19].TranslateY;
                Object[num19].TranslateZ += Extra[num19].TranslateZ;
            }
        }
        for (num19 = 29; num19 <= 34; num19++)
        {
            if (Object[num19].Visible == 1)
            {
                if (Object[num19].TranslateY < 720.0f)
                {
                    Object[num19].Visible = 0;
                    continue;
                }
                Extra[num19].TranslateX *= 0.97f;
                Extra[num19].TranslateZ *= 0.97f;
                Extra[num19].TranslateY--;
                Object[num19].TranslateX += Extra[num19].TranslateX;
                Object[num19].TranslateY += Extra[num19].TranslateY;
                Object[num19].TranslateZ += Extra[num19].TranslateZ;
            }
        }
        for (num19 = 35; num19 <= 36; num19++)
        {
            if (Object[num19].Visible == 1)
            {
                if (Object[num19].TranslateY < 720.0f)
                {
                    Object[num19].Visible = 0;
                    continue;
                }
                Extra[num19].TranslateX *= 0.99f;
                Extra[num19].TranslateZ *= 0.99f;
                Extra[num19].TranslateY--;
                Object[num19].TranslateX += Extra[num19].TranslateX;
                Object[num19].TranslateY += Extra[num19].TranslateY;
                Object[num19].TranslateZ += Extra[num19].TranslateZ;
            }
        }
        for (num19 = 49; num19 <= 60; num19++)
        {
            if (Object[num19].Visible == 1 && Object[num19].Parent == -1)
            {
                if (Object[num19].TranslateY < 0.0f)
                {
                    Object[num19].Visible = 0;
                    Object[num19 + 12].Visible = 0;
                    continue;
                }
                Extra[num19].TranslateX *= 0.98f;
                Extra[num19].TranslateZ *= 0.98f;
                Extra[num19].TranslateY -= 3.0f;
                Object[num19].TranslateX += Extra[num19].TranslateX;
                Object[num19].TranslateY += Extra[num19].TranslateY;
                Object[num19].TranslateZ += Extra[num19].TranslateZ;
            }
        }
    }

void Bh2Engine::Frame(const Bh2FrameInput& input)
    {
        if (gamestatus != 3)
        {
            return;
        }
        FrameNumber++;
        if (input.Key != '\0')
        {
            HandleKey(input.Key);
        }
        if (gunmode <= 3)
        {
            if (freezegun == 0)
            {
                HandleMouse(input);
            }
            resetviewmatrix();
            setviewmatrix();
            VehicleManager();
            WeaponsManager();
            BarDisplay();
            if (sound == 1)
            {
                SoundManager();
            }
            if (++framecount2 >= 2)
            {
                framecount2 = 0;
            }
            if (++framecount3 >= 3)
            {
                framecount3 = 0;
            }
            if (++framecount4 >= 4)
            {
                framecount4 = 0;
            }
            if (++framecount5 >= 5)
            {
                framecount5 = 0;
            }
            if (++framecount6 >= 6)
            {
                framecount6 = 0;
            }
            floatcount1 += 4.1f;
            floatcount2 += 6.0f;
            floatcount3 += 9.5f;
            floatcount4 += 12.2f;
            if (floatcount1 > 360.0f)
            {
                floatcount1 -= 360.0f;
            }
            if (floatcount2 > 360.0f)
            {
                floatcount2 -= 360.0f;
            }
            if (floatcount3 > 360.0f)
            {
                floatcount3 -= 360.0f;
            }
            if (floatcount4 > 360.0f)
            {
                floatcount4 -= 360.0f;
            }
            FrameManager();
        }
        if (bullets == 0 && rounds == 0 && missiles == 0 && clip == 0 && framedelay > 90 && --framedelay == 90 && percentage > 0.0f)
        {
            damage = 0;
        }
        AdvanceAudio(0.029);
        Running = (gamestatus == 3);
        Level = level;
        Paused = (gunmode > 3);
    }

void Bh2Engine::HandleKey(char ch)
    {
        switch (ch)
        {
        case ' ':
            gunmode++;
            guncount = 0;
            if (gunmode == 2)
            {
                if (bullets <= 0 && clip > 0)
                {
                    gunmode = 2;
                }
                else
                {
                    gunmode = 0;
                }
            }
            if (gunmode == 3)
            {
                gunmode = 1;
            }
            if (gunmode == 4)
            {
                if (bullets > 0)
                {
                    gunmode = 0;
                }
                else
                {
                    gunmode = 1;
                }
            }
            Object[20].Visible = 0;
            Object[21].Visible = 0;
            Object[22].Visible = 0;
            Object[23].Visible = 0;
            Object[24].Visible = 0;
            Object[25].Visible = 0;
            Object[26].Visible = 0;
            Object[27].Visible = 0;
            Object[28].Visible = 0;
            if (gunmode == 0)
            {
                if (altgun1 == 0)
                {
                    Object[20].Visible = 1;
                    Object[21].Visible = 1;
                    Object[22].Visible = 1;
                }
                if (altgun1 == 1)
                {
                    Object[23].Visible = 1;
                }
                if (altgun1 == 2)
                {
                    Object[25].Visible = 1;
                }
            }
            if (gunmode == 1 && altgun2 == 0)
            {
                Object[24].Visible = 1;
            }
            if (gunmode == 2)
            {
                Object[26].Visible = 1;
                Object[27].Visible = 1;
            }
            break;
        case 'g':
            gunmode = 2;
            Object[20].Visible = 0;
            Object[21].Visible = 0;
            Object[22].Visible = 0;
            Object[23].Visible = 0;
            Object[24].Visible = 0;
            Object[25].Visible = 0;
            Object[26].Visible = 1;
            Object[27].Visible = 1;
            Object[28].Visible = 0;
            break;
        case 'f':
            if (Extra[19].Alive == 1 && flares > 0 && daytime == 0)
            {
                Extra[28].Weapon = 1;
            }
            break;
        case 'm':
            if (freezegun == 0)
            {
                if (launcher1 == 1)
                {
                    Extra[470].Weapon = 1;
                    launcher1 = 0;
                }
                else if (launcher2 == 1)
                {
                    Extra[471].Weapon = 1;
                    launcher2 = 0;
                }
            }
            break;
        case 'b':
            if (freezegun == 0 && bombers > 0)
            {
                bombers = 0;
                bomberdir = (float)(rand() >> 7) * 1.40625f;
                for (int i = 133; i <= 141; i++)
                {
                    Object[i].Visible = 1;
                }
            }
            break;
        case '\x1b':
            gamestatus = 1;
            break;
        case 'p':
            gunmode ^= 4;
            if (gunmode > 3)
            {
                StopVehicleLoops();
            }
            break;
        case 's':
            sound ^= 1;
            if (sound == 0)
            {
                StopVehicleLoops();
            }
            break;
        case 'i':
        case 'r':
            minvert ^= 1;
            if (!DirectMouseAim)
            {
                camerax = 0.0f - camerax;
            }
            break;
        case 'a':
            if (!DirectMouseAim)
            {
                mousemode ^= 1;
            }
            break;
        case '1':
            if (true)
            {
                cheat ^= 1;
            }
            break;
        case '2':
            if (true)
            {
                train ^= 1;
            }
            break;
        case '=':
            if (true)
            {
                percentage = 0.0f;
            }
            break;
        }
    }

void Bh2Engine::StopVehicleLoops()
    {
        IDirectSoundBuffer_Stop(DSndBuf[20]);
        IDirectSoundBuffer_Stop(DSndBuf[21]);
        IDirectSoundBuffer_Stop(DSndBuf[22]);
        IDirectSoundBuffer_Stop(DSndBuf[23]);
        IDirectSoundBuffer_Stop(DSndBuf[24]);
        IDirectSoundBuffer_Stop(DSndBuf[25]);
        IDirectSoundBuffer_Stop(DSndBuf[26]);
    }

void Bh2Engine::HandleMouse(const Bh2FrameInput& input)
    {
        mousexold = mousex;
        mouseyold = mousey;
        if (input.ButtonEvent == Bh2ButtonEvent::Down)
        {
            mousestate = 1;
        }
        if (input.ButtonEvent == Bh2ButtonEvent::Up)
        {
            mousestate = 0;
        }
        if (DirectMouseAim)
        {
            cameray = std::fmod(cameray - input.AimDeltaX * 0.1f, 360.0f);
            camerax += input.AimDeltaY * 0.1f * (float)((minvert == 0) ? 1 : (-1));
        }
        else
        {
            mousex = input.CursorX - 320;
            mousey = input.CursorY - 240;
            if (mousex < -320)
            {
                mousex = -320;
            }
            if (mousex > 319)
            {
                mousex = 319;
            }
            if (mousey < -240)
            {
                mousey = -240;
            }
            if (mousey > 239)
            {
                mousey = 239;
            }
            mousedeltax = mousex - mousexold;
            mousedeltay = mousey - mouseyold;
            fmousedeltay = mousedeltay;
            fmousex = mousex;
            if (mousemode == 0)
            {
                cameray -= fmousex * mscalex;
            }
            else
            {
                cameray -= fabs(fmousex / 20.0f) * fmousex * mscalex * 0.1f;
            }
            if (minvert == 0)
            {
                camerax -= fmousedeltay * 0.2f;
            }
            else
            {
                camerax += fmousedeltay * 0.2f;
            }
        }
        if (camerax > 80.0f)
        {
            camerax = 80.0f;
        }
        if (camerax < -25.0f)
        {
            camerax = -25.0f;
        }
        if (cameray < 0.0f)
        {
            cameray += 360.0f;
        }
        if (cameray > 360.0f)
        {
            cameray -= 360.0f;
        }
        Object[19].RotateY = cameray;
        Object[19].RotateX = camerax;
        Object[1].RotateY = cameray;
        Object[1].RotateX = camerax;
        if (altgun1 == 0 && gunmode == 0)
        {
            if (mousestate != 0 && Extra[19].Alive == 1 && bullets > 0)
            {
                if (guncount == 0)
                {
                    Extra[21].Weapon = 1;
                    Extra[21].Count = 6;
                }
                if (guncount == 3)
                {
                    Extra[22].Weapon = 1;
                    Extra[22].Count = 6;
                }
            }
            if (++guncount > 6)
            {
                guncount = 0;
            }
        }
        if (altgun1 == 1 && gunmode == 0)
        {
            if (mousestate != 0 && Extra[19].Alive == 1 && guncount == 0 && bullets > 0)
            {
                Extra[23].Weapon = 1;
                Extra[23].Count = 2;
            }
            if (++guncount > 2)
            {
                guncount = 0;
            }
        }
        if (altgun1 == 2 && gunmode == 0)
        {
            if (mousestate != 0 && Extra[19].Alive == 1 && guncount == 0 && bullets > 0)
            {
                Extra[25].Weapon = 1;
                Extra[25].Count = 2;
            }
            if (++guncount > 2)
            {
                guncount = 0;
            }
        }
        if (altgun2 == 0 && gunmode == 1)
        {
            if (mousestate != 0 && Extra[19].Alive == 1 && guncount == 0 && rounds > 0)
            {
                Extra[24].Weapon = 1;
                Extra[24].Count = 8;
                guncount++;
            }
            if (guncount > 0)
            {
                guncount++;
            }
            if (guncount > 30)
            {
                guncount = 0;
            }
        }
        if (gunmode == 2)
        {
            if (mousestate != 0 && buttontoggle == 0 && clip > 0 && Extra[19].Alive == 1 && guncount == 0)
            {
                Extra[26].Weapon = 1;
                Extra[26].Count = 5;
                buttontoggle = 1;
            }
            if (mousestate == 0)
            {
                buttontoggle = 0;
            }
            if (++guncount > 3)
            {
                guncount = 0;
            }
        }
        if (gunmode == 3)
        {
            if (mousestate != 0 && buttontoggle == 0 && flares > 0 && Extra[19].Alive == 1 && guncount == 0)
            {
                Extra[28].Weapon = 1;
                Extra[28].Count = 10;
                buttontoggle = 1;
            }
            if (mousestate == 0)
            {
                buttontoggle = 0;
            }
            if (++guncount > 3)
            {
                guncount = 0;
            }
        }
    }

void Bh2Engine::ApplyPortSettings(int newMousemode, int newMinvert, int newSound, bool directMouseAim)
    {
        if (newMinvert != minvert)
        {
            minvert = newMinvert;
            if (!DirectMouseAim)
            {
                camerax = 0.0f - camerax;
            }
        }
        mousemode = newMousemode;
        DirectMouseAim = directMouseAim;
        if (newSound != sound)
        {
            sound = newSound;
            if (sound == 0)
            {
                StopVehicleLoops();
            }
        }
    }

void Bh2Engine::ReadIn(const Bh2StartSettings& s)
    {
        level = std::max(1, s.Level);
        windowsize = s.WindowSize;
        mousemode = (s.MouseMode ? 1 : 0);
        minvert = (s.InvertMouse ? 1 : 0);
        DirectMouseAim = s.DirectMouseAim;
        sound = (s.Sound ? 1 : 0);
        bitdepth = 16;
        switch (windowsize)
        {
        case 640:
            sxoff = 0.0f;
            syoff = 0.0f;
            windowheight = 480;
            break;
        case 800:
            sxoff = 160.0f;
            syoff = 120.0f;
            windowheight = 600;
            break;
        case 1024:
            sxoff = 384.0f;
            syoff = 288.0f;
            windowheight = 768;
            break;
        default:
            windowsize = 640;
            sxoff = 0.0f;
            syoff = 0.0f;
            windowheight = 480;
            break;
        }
    }

} // namespace bh2::core
