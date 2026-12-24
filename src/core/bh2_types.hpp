#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace bh2::core {

enum class Bh2ButtonEvent : int {
    None = 0,
    Down = 1,
    Up = 2
};

enum class Bh2HudKind : int {
    Rect = 0,
    Icon = 1,
    Text = 2
};

enum class Bh2LightType : int {
    None = 0,
    Distant = 1,
    Point = 2,
    Spot = 3
};

enum class Bh2PolyClass : int {
    Smooth = 0,
    SmoothL = 1,
    Textured = 2,
    TexturedL = 3,
    Reflected = 4
};

enum class Bh2SoundCommandType : int {
    Play = 0,
    Stop = 1,
    SetVolume = 2
};

struct Bh2FrameInput {
    char Key = 0;
    Bh2ButtonEvent ButtonEvent = Bh2ButtonEvent::None;
    int CursorX = 0;
    int CursorY = 0;
    float AimDeltaX = 0.0f;
    float AimDeltaY = 0.0f;
};

struct Bh2StartSettings {
    int Level = 1;
    int WindowSize = 640;
    bool MouseMode = false;
    bool InvertMouse = false;
    bool Sound = true;
    bool DirectMouseAim = false;

    static Bh2StartSettings Default(int level) {
        Bh2StartSettings s;
        s.Level = level;
        s.WindowSize = 640;
        s.Sound = true;
        return s;
    }
};

struct Bh2Outcome {
    int GameStatus = 0;
    int Level = 1;
    bool Lost() const { return GameStatus == 0; }
    bool Exited() const { return GameStatus == 1; }
};

struct Bh2RasterState {
    int Color = 0;
    int Surface = 0;
    int Mode = 0;
    bool ZEnable = false;
    bool ZWrite = false;
    bool ColorKeyEnable = false;
};

struct Bh2Draw {
    int Object = 0;
    int Start = 0;
    int Polys = 0;
    Bh2PolyClass Class = Bh2PolyClass::Smooth;
    Bh2RasterState State{};
    int LightMask = 0;
    float m1 = 0, m2 = 0, m3 = 0;
    float m4 = 0, m5 = 0, m6 = 0;
    float m7 = 0, m8 = 0, m9 = 0;
    float m10 = 0, m11 = 0, m12 = 0;
    int Generation = 0;
};

struct Bh2SortedPoly {
    int Sides = 0;
    int VertexStart = 0;
    Bh2RasterState State{};
};

struct Bh2Light {
    Bh2LightType Type = Bh2LightType::None;
    float px = 0, py = 0, pz = 0;
    float dx = 0, dy = 0, dz = 0;
    float Brightness = 0;
    float FalloffRecip = 0;
    float ConeK = 0;
};

struct Bh2HudItem {
    Bh2HudKind Kind = Bh2HudKind::Rect;
    float X = 0, Y = 0, W = 0, H = 0;
    int Color = 0;
    float U0 = 0, V0 = 0, U1 = 0, V1 = 0;
    std::string Text;
};

struct Bh2RenderList {
    std::vector<Bh2Draw> Draws;
    std::vector<Bh2SortedPoly> Sorted;
    std::vector<float> SortedVertices;
    int SortedVertexCount = 0;
    std::array<Bh2Light, 8> Lights{};
    bool Aborted = false;
    int RejectedObjects = 0;
    int ClippedSortPolys = 0;

    Bh2RenderList() {
        Draws.reserve(1024);
        Sorted.reserve(512);
        SortedVertices.resize(24576, 0.0f);
    }

    void Clear() {
        Draws.clear();
        Sorted.clear();
        SortedVertexCount = 0;
        Aborted = false;
        RejectedObjects = 0;
        ClippedSortPolys = 0;
    }
};

struct Bh2SoundCommand {
    Bh2SoundCommandType Type = Bh2SoundCommandType::Play;
    int Buffer = 0;
    int Value = 0;
    Bh2SoundCommand() = default;
    Bh2SoundCommand(Bh2SoundCommandType t, int b, int v) : Type(t), Buffer(b), Value(v) {}
};

struct Bh2SoundData {
    std::string File;
    int SampleRate = 22050;
    int InitialVolume = 0;
    std::vector<uint8_t> Samples;
    int MissingBytes = 0;
};

struct Bh2Surface {
    int Id = 0;
    std::string File;
    int Width = 0;
    int Height = 0;
    int Frame = 0;
    bool ColorKey = false;
    std::vector<uint16_t> Texels;
};

struct DropInfo {
    uint8_t passtoggle = 0;
    uint8_t passmask = 0;
    uint8_t passnumber = 0;
    uint8_t paratoggle = 0;
    uint8_t vicinity = 0;
    uint8_t troops1 = 0;
    uint8_t troops2 = 0;
    uint8_t hdrop = 0;
    uint8_t adrop = 0;
    uint8_t pdrop = 0;
    uint8_t mdrop = 0;
    uint8_t hcount = 0;
    uint8_t acount = 0;
    uint8_t pcount = 0;
    uint8_t mcount = 0;
};

struct ExtraInfo {
    int Mode = 0;
    int Count = 0;
    int Count2 = 0;
    float VectorX = 0, VectorY = 0, VectorZ = 0;
    float Velocity = 0;
    float Acceleration = 0;
    float MaxSpeed = 0;
    float Reverse = 0;
    float RotateX = 0, RotateY = 0, RotateZ = 0;
    float TranslateX = 0, TranslateY = 0, TranslateZ = 0;
    float Steer = 0, SteerDir = 0;
    float Pitch = 0, PitchDir = 0;
    float Climb = 0, ClimbDir = 0;
    float Gravity = 0;
    float Temp = 0;
    int Weapon = 0;
    int Alive = 0;
    int Radius = 0;
    int Ammo = 0;
    int Fire = 0;
    int Delay = 0;
    int Mode2 = 0;
};

struct ObjectInfo {
    int Visible = 0;
    int DataPtr = 0;
    int DataPtrBackup = 0;
    int Parent = 0;
    int Child = 0;
    float Mat1 = 0, Mat4 = 0, Mat7 = 0;
    float Mat2 = 0, Mat5 = 0, Mat8 = 0;
    float Mat3 = 0, Mat6 = 0, Mat9 = 0;
    float Mat10 = 0, Mat11 = 0, Mat12 = 0;
    float RotateX = 0, RotateY = 0, RotateZ = 0;
    float ScaleX = 0, ScaleY = 0, ScaleZ = 0;
    float TranslateX = 0, TranslateY = 0, TranslateZ = 0;
    float RotateXInc = 0, RotateYInc = 0, RotateZInc = 0;
    float VectorX = 0, VectorY = 0, VectorZ = 0;
    int LightMask = 0;
};

struct ParticleInfo {
    int Visible = 0;
    float ScaleX = 0, ScaleY = 0;
    float TranslateX = 0, TranslateY = 0, TranslateZ = 0;
    float TranslateXInc = 0, TranslateYInc = 0, TranslateZInc = 0;
    float Shade = 0;
};

struct TextureInfo {
    int txtrsurf = 0;
    int frame = 0;
};

union Word {
    int32_t i;
    uint32_t u;
    float f;
    Word() : u(0) {}
};

struct LevelCommand {
    std::string name;
    std::vector<int> args;
};

} // namespace bh2::core
