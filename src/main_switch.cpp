#include "assets/images.hpp"
#include "assets/ini.hpp"
#include "assets/loc.hpp"
#include "assets/model3db.hpp"
#include "audio/switch_audio.hpp"
#include "core/bh2_engine.hpp"
#include "platform/fs.hpp"
#include "render/gles_renderer.hpp"

#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <switch.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <unordered_map>
#include <vector>

namespace {

static const char* kDataRoot = "sdmc:/switch/BH2002-NX/data";
static const char* kSaveDir  = "sdmc:/switch/BH2002-NX/saves";
static const char* kIniPath  = "sdmc:/switch/BH2002-NX/BH2002.ini";

struct SaveSlot {
    bool used = false;
    int level = 1;
    int score = 0;
};

enum class AppScreen {
    Title,
    LevelSelect,
    Vehicles,
    Options,
    Playing,
    Pause,
    GameOver
};

struct VehicleEntry {
    const char* nameEn;
    const char* nameVi;
    const char* file;
    const char* tex;
    float scale;
};

static const VehicleEntry kVehicles[] = {
    {"MBT-70 Main Battle Tank",  "",       "vehicles/MBT70.3DB", "vehicles/MBT70.tga",       0.065f},
    {"APC-1 Armored Carrier",    "",     "vehicles/apc1.3DB",  "vehicles/APC.tga",         0.085f},
    {"APC-2 Armored Carrier",    "",     "vehicles/Apc2.3DB",  "vehicles/APC.tga",         0.085f},
    {"APC-3 Armored Carrier",    "",     "vehicles/Apc3.3DB",  "vehicles/APC.tga",         0.085f},
    {"F-104 Starfighter",        "",      "vehicles/F104.3DB",  "vehicles/Jets.tga",        0.060f},
    {"B-58 Hustler Bomber",      "",     "vehicles/B58.3DB",   "vehicles/Jets.tga",        0.045f},
    {"AH-1 Cobra Gunship",       "",     "vehicles/Cobra.3DB", "vehicles/Helicopters.tga", 0.055f},
    {"CH-53 Sea Stallion",       "",     "vehicles/Ch53.3DB",  "vehicles/Helicopters.tga", 0.042f},
    {"C-130 Hercules Transport", "",     "vehicles/C130.3DB",  "vehicles/C130.tga",        0.032f},
};
static constexpr int kNumVehicles = static_cast<int>(sizeof(kVehicles) / sizeof(kVehicles[0]));

// EGL state
static EGLDisplay g_eglDisplay = EGL_NO_DISPLAY;
static EGLContext g_eglContext = EGL_NO_CONTEXT;
static EGLSurface g_eglSurface = EGL_NO_SURFACE;

static bool InitEgl(NWindow* win) {
    g_eglDisplay = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!g_eglDisplay) return false;
    eglInitialize(g_eglDisplay, nullptr, nullptr);
    if (!eglBindAPI(EGL_OPENGL_ES_API)) return false;

    EGLConfig config;
    EGLint numConfigs = 0;
    // Request 4x hardware MSAA for crisp, smooth 3D silhouettes (vehicles, gun, planes, horizon), with clean fallbacks
    static const EGLint fbAttrs4x[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, 8,
        EGL_DEPTH_SIZE, 24,
        EGL_SAMPLE_BUFFERS, 1,
        EGL_SAMPLES, 4,
        EGL_NONE
    };
    static const EGLint fbAttrs2x[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, 8,
        EGL_DEPTH_SIZE, 24,
        EGL_SAMPLE_BUFFERS, 1,
        EGL_SAMPLES, 2,
        EGL_NONE
    };
    static const EGLint fbAttrs0[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, 8,
        EGL_DEPTH_SIZE, 24,
        EGL_NONE
    };
    if (!eglChooseConfig(g_eglDisplay, fbAttrs4x, &config, 1, &numConfigs) || numConfigs == 0) {
        if (!eglChooseConfig(g_eglDisplay, fbAttrs2x, &config, 1, &numConfigs) || numConfigs == 0) {
            if (!eglChooseConfig(g_eglDisplay, fbAttrs0, &config, 1, &numConfigs) || numConfigs == 0) return false;
        }
    }
    g_eglSurface = eglCreateWindowSurface(g_eglDisplay, config, win, nullptr);
    if (!g_eglSurface) return false;

    static const EGLint ctxAttrs[] = {
        EGL_CONTEXT_CLIENT_VERSION, 2,
        EGL_NONE
    };
    g_eglContext = eglCreateContext(g_eglDisplay, config, EGL_NO_CONTEXT, ctxAttrs);
    if (!g_eglContext) return false;
    eglMakeCurrent(g_eglDisplay, g_eglSurface, g_eglSurface, g_eglContext);
    eglSwapInterval(g_eglDisplay, 1);
    return true;
}

static void DeinitEgl() {
    if (g_eglDisplay != EGL_NO_DISPLAY) {
        eglMakeCurrent(g_eglDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (g_eglContext != EGL_NO_CONTEXT) eglDestroyContext(g_eglDisplay, g_eglContext);
        if (g_eglSurface != EGL_NO_SURFACE) eglDestroySurface(g_eglDisplay, g_eglSurface);
        eglTerminate(g_eglDisplay);
    }
    g_eglDisplay = EGL_NO_DISPLAY;
    g_eglContext = EGL_NO_CONTEXT;
    g_eglSurface = EGL_NO_SURFACE;
}

static std::string SaveSlotPath(int slot) {
    char buf[128];
    std::snprintf(buf, sizeof(buf), "%s/slot_%d.bin", kSaveDir, slot + 1);
    return buf;
}

static void LoadSaves(SaveSlot slots[3]) {
    for (int i = 0; i < 3; ++i) {
        std::vector<uint8_t> b;
        if (bh2::fs::ReadAbsBytes(SaveSlotPath(i), b) && b.size() >= 12 &&
            b[0] == 'B' && b[1] == 'H' && b[2] == '2' && b[3] == 'S') {
            slots[i].used = true;
            std::memcpy(&slots[i].level, b.data() + 4, 4);
            std::memcpy(&slots[i].score, b.data() + 8, 4);
            slots[i].level = std::clamp(slots[i].level, 1, 99);
        }
    }
}

static void WriteSave(int slot, const SaveSlot& s) {
    uint8_t buf[12];
    buf[0] = 'B'; buf[1] = 'H'; buf[2] = '2'; buf[3] = 'S';
    std::memcpy(buf + 4, &s.level, 4);
    std::memcpy(buf + 8, &s.score, 4);
    bh2::fs::WriteAbsBytes(SaveSlotPath(slot), buf, sizeof(buf));
}

// HD Rumble helper
static HidVibrationDeviceHandle g_vibHandles[2];
static bool g_vibReady = false;
static float g_rumbleTimer = 0.0f;
static float g_rumbleAmp = 0.0f;

static void InitRumble() {
    Result rc = hidInitializeVibrationDevices(g_vibHandles, 2, HidNpadIdType_Handheld, HidNpadStyleTag_NpadHandheld);
    if (R_SUCCEEDED(rc)) g_vibReady = true;
}

static void TriggerRumble(float amp, float duration) {
    if (!g_vibReady) return;
    if (amp >= g_rumbleAmp || g_rumbleTimer <= 0.0f) {
        g_rumbleAmp = std::clamp(amp, 0.0f, 1.0f);
        g_rumbleTimer = duration;
    }
}

static void UpdateRumble(float dt) {
    if (!g_vibReady) return;
    HidVibrationValue vals[2]{};
    if (g_rumbleTimer > 0.0f) {
        g_rumbleTimer -= dt;
        float a = (g_rumbleTimer > 0.0f) ? g_rumbleAmp : 0.0f;
        vals[0] = {a, 160.0f, a * 0.7f, 320.0f};
        vals[1] = {a, 160.0f, a * 0.7f, 320.0f};
    } else {
        g_rumbleAmp = 0.0f;
        vals[0] = {0.0f, 160.0f, 0.0f, 320.0f};
        vals[1] = {0.0f, 160.0f, 0.0f, 320.0f};
    }
    hidSendVibrationValues(g_vibHandles, vals, 2);
}


struct MenuArt {
    uint32_t ini[4]{};
    uint32_t fondo[4]{};
    uint32_t bordeIzq = 0, bordeDer = 0;
    uint32_t bordeSup1 = 0, bordeSup2 = 0;
    uint32_t bordeInf1 = 0, bordeInf2 = 0;
    uint32_t titulo = 0;
    uint32_t metraOff = 0, metraOn = 0;
    uint32_t accRifle = 0, accRadio = 0, accClipboard = 0;

    // Menu label art
    uint32_t lblExitEn = 0, lblHelpEn = 0, lblPlayEn = 0, lblLoadEn = 0, lblCreditsEn = 0;

    void Load(bh2::render::GlesRenderer& r) {
        // Original bunker & corkboard TGAs store alpha=0 in the 32-bit header; force opaque alpha=255
        ini[0] = r.LoadTextureFile("Fichas/TEXMENU/ini01.tga", true, true);
        ini[1] = r.LoadTextureFile("Fichas/TEXMENU/ini02.tga", true, true);
        ini[2] = r.LoadTextureFile("Fichas/TEXMENU/ini03.tga", true, true);
        ini[3] = r.LoadTextureFile("Fichas/TEXMENU/ini04.tga", true, true);

        fondo[0] = r.LoadTextureFile("Fichas/TEXMENU/fondo01.tga", true, true);
        fondo[1] = r.LoadTextureFile("Fichas/TEXMENU/fondo02.tga", true, true);
        fondo[2] = r.LoadTextureFile("Fichas/TEXMENU/fondo03.tga", true, true);
        fondo[3] = r.LoadTextureFile("Fichas/TEXMENU/fondo04.tga", true, true);

        bordeIzq  = r.LoadTextureFile("Fichas/TEXMENU/bordeizq.tga", true);
        bordeDer  = r.LoadTextureFile("Fichas/TEXMENU/bordeder.tga", true);
        bordeSup1 = r.LoadTextureFile("Fichas/TEXMENU/bordesup1.tga", true);
        bordeSup2 = r.LoadTextureFile("Fichas/TEXMENU/bordesup2.tga", true);
        bordeInf1 = r.LoadTextureFile("Fichas/TEXMENU/bordeinf1.tga", true);
        bordeInf2 = r.LoadTextureFile("Fichas/TEXMENU/bordeinf2.tga", true);

        titulo       = r.LoadTextureFile("Fichas/TEXMENU/beachhead titulo.tga", true);
        metraOff     = r.LoadTextureFile("Fichas/TEXMENU/metralletaoff.tga", true);
        metraOn      = r.LoadTextureFile("Fichas/TEXMENU/metralletaon.tga", true);
        accRifle     = r.LoadTextureFile("Fichas/TEXMENU/metralletita.tga", true);
        accRadio     = r.LoadTextureFile("Fichas/TEXMENU/radio.tga", true);
        accClipboard = r.LoadTextureFile("Fichas/TEXMENU/espejito.tga", true);

        lblExitEn    = r.LoadTextureFile("Fichas/TEXMENU/exit.tga", true);
        lblHelpEn    = r.LoadTextureFile("Fichas/TEXMENU/help.tga", true);
        lblPlayEn    = r.LoadTextureFile("Fichas/TEXMENU/play.tga", true);
        lblLoadEn    = r.LoadTextureFile("Fichas/TEXMENU/load game.tga", true);
        lblCreditsEn = r.LoadTextureFile("Fichas/TEXMENU/credits.tga", true);

    }

    void DrawBunkerBg(bh2::render::GlesRenderer& r) const {
        if (ini[0] && ini[1] && ini[2] && ini[3]) {
            r.DrawTexture(ini[0],   0.0f,   0.0f, 640.0f, 360.0f);
            r.DrawTexture(ini[1], 640.0f,   0.0f, 640.0f, 360.0f);
            r.DrawTexture(ini[2],   0.0f, 360.0f, 640.0f, 360.0f);
            r.DrawTexture(ini[3], 640.0f, 360.0f, 640.0f, 360.0f);
        } else {
            r.DrawRect(0, 0, 1280, 720, 0.08f, 0.10f, 0.07f, 1.0f);
        }
    }

    // Authentic Beach Head 2002 metallic corkboard + riveted steel frame (from Bh2Frontend.DrawCorcho + Laterales)
    void DrawSubmenuFrame(bh2::render::GlesRenderer& r) const {
        if (fondo[0] && fondo[1] && fondo[2] && fondo[3]) {
            r.DrawTexture(fondo[0], 0.10f * 1280.0f, -0.0333f * 720.0f, 0.40f * 1280.0f, 0.5333f * 720.0f);
            r.DrawTexture(fondo[1], 0.50f * 1280.0f, -0.0333f * 720.0f, 0.40f * 1280.0f, 0.5333f * 720.0f);
            r.DrawTexture(fondo[2], 0.10f * 1280.0f,  0.5000f * 720.0f, 0.40f * 1280.0f, 0.5333f * 720.0f);
            r.DrawTexture(fondo[3], 0.50f * 1280.0f,  0.5000f * 720.0f, 0.40f * 1280.0f, 0.5333f * 720.0f);
            // Slight dark veil for crisp text readability over corkboard
            r.DrawRect(0.10f * 1280.0f, 0.08f * 720.0f, 0.80f * 1280.0f, 0.84f * 720.0f, 0.02f, 0.04f, 0.02f, 0.45f);
        } else {
            r.DrawRect(0, 0, 1280, 720, 0.05f, 0.07f, 0.05f, 1.0f);
        }
        // Riveted steel borders (Laterales(0.2f))
        if (bordeSup1) r.DrawTexture(bordeSup1, 0.0f,           0.0f,            0.5f * 1280.0f, 0.2666f * 720.0f);
        if (bordeSup2) r.DrawTexture(bordeSup2, 0.5f * 1280.0f, 0.0f,            0.5f * 1280.0f, 0.2666f * 720.0f);
        if (bordeIzq)  r.DrawTexture(bordeIzq,  0.0f,           0.0f,            0.2f * 1280.0f, 720.0f);
        if (bordeDer)  r.DrawTexture(bordeDer,  0.8f * 1280.0f, 0.0f,            0.2f * 1280.0f, 720.0f);
        if (bordeInf1) r.DrawTexture(bordeInf1, 0.0f,           0.7333f * 720.0f, 0.5f * 1280.0f, 0.2666f * 720.0f);
        if (bordeInf2) r.DrawTexture(bordeInf2, 0.5f * 1280.0f, 0.7333f * 720.0f, 0.5f * 1280.0f, 0.2666f * 720.0f);
    }
};

// Read active Switch SixAxis gyro angular velocity (rad/s) cleanly for Handheld, Pro Controller, or Dual Joy-Con
static bool ReadActiveGyro(PadState& pad, const HidSixAxisSensorHandle sixAxis[4],
                           float& outYawRate, float& outPitchRate) {
    outYawRate = 0.0f;
    outPitchRate = 0.0f;

    u32 style = padGetStyleSet(&pad);
    HidSixAxisSensorState sa{};
    bool got = false;

    if (style & HidNpadStyleTag_NpadHandheld) {
        if (hidGetSixAxisSensorStates(sixAxis[0], &sa, 1) > 0) got = true;
    } else if (style & HidNpadStyleTag_NpadFullKey) {
        if (hidGetSixAxisSensorStates(sixAxis[1], &sa, 1) > 0) got = true;
    } else if (style & HidNpadStyleTag_NpadJoyDual) {
        // Right Joy-Con (index 3) is primary aiming hand; fallback to Left (index 2)
        if (hidGetSixAxisSensorStates(sixAxis[3], &sa, 1) > 0) got = true;
        else if (hidGetSixAxisSensorStates(sixAxis[2], &sa, 1) > 0) got = true;
    } else {
        for (int i = 0; i < 4; ++i) {
            if (hidGetSixAxisSensorStates(sixAxis[i], &sa, 1) > 0) {
                if (std::fabs(sa.angular_velocity.x) + std::fabs(sa.angular_velocity.y) + std::fabs(sa.angular_velocity.z) > 0.001f) {
                    got = true;
                    break;
                }
            }
        }
    }

    if (!got) return false;

    // libnx angular_velocity is in revolutions/sec (1.0 = 360 deg/s).
    // Combining Y (vertical) + Z (tilted screen) keeps yaw natural in both upright and tilted handheld/Pro grip.
    float yaw   = -(sa.angular_velocity.y * 0.85f + sa.angular_velocity.z * 0.55f);
    float pitch = -sa.angular_velocity.x;

    // Ultra-fine deadzone (~0.7 deg/s) eliminates idle drift while preserving micro-aim precision
    if (std::fabs(yaw) < 0.002f) yaw = 0.0f;
    if (std::fabs(pitch) < 0.002f) pitch = 0.0f;

    outYawRate = yaw;
    outPitchRate = pitch;
    return (yaw != 0.0f || pitch != 0.0f);
}

} // namespace

int main(int argc, char* argv[]) {
    bool romfsOk = R_SUCCEEDED(romfsInit());
    mkdir("sdmc:/switch", 0755);
    mkdir("sdmc:/switch/BH2002-NX", 0755);
    mkdir(kSaveDir, 0755);

    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);

    // SixAxis gyro handles: [0]=Handheld, [1]=Pro/FullKey, [2]=JoyDual L, [3]=JoyDual R
    HidSixAxisSensorHandle sixAxis[4]{};
    hidGetSixAxisSensorHandles(&sixAxis[0], 1, HidNpadIdType_Handheld, HidNpadStyleTag_NpadHandheld);
    hidStartSixAxisSensor(sixAxis[0]);
    hidGetSixAxisSensorHandles(&sixAxis[1], 1, HidNpadIdType_No1, HidNpadStyleTag_NpadFullKey);
    hidStartSixAxisSensor(sixAxis[1]);
    hidGetSixAxisSensorHandles(&sixAxis[2], 2, HidNpadIdType_No1, HidNpadStyleTag_NpadJoyDual);
    hidStartSixAxisSensor(sixAxis[2]);
    hidStartSixAxisSensor(sixAxis[3]);

    hidInitializeTouchScreen();
    InitRumble();

    // Native 1280x720 window (no nwindowSetCrop!)
    NWindow* win = nwindowGetDefault();
    nwindowSetDimensions(win, 1280, 720);
    if (!InitEgl(win)) {
        return 1;
    }

    // Prefer SD card data folder if present (allows NRO & custom overrides); otherwise fall back to NSP RomFS
    struct stat stData{};
    if (stat("sdmc:/switch/BH2002-NX/data/BH2Game", &stData) == 0) {
        bh2::fs::Init(kDataRoot);
    } else if (romfsOk && stat("romfs:/data/BH2Game", &stData) == 0) {
        bh2::fs::Init("romfs:/data");
    } else {
        bh2::fs::Init(kDataRoot);
    }

    bh2::assets::Settings cfg;
    cfg.Load(kIniPath);

    bh2::assets::Localization loc;
    loc.Load();

    bh2::render::GlesRenderer renderer;
    renderer.Init();
    renderer.SetLocalization(&loc);

    bh2::audio::SwitchAudio audio;
    audio.Init();
    audio.SetEnabled(cfg.fxOn);
    audio.SetMusicEnabled(cfg.musicOn);
    audio.LoadUiBank("Fichas/sfx/sonidos.dat");
    audio.PlayMusic("Fichas/sfx/Menu.xm", true);

    MenuArt menuArt;
    menuArt.Load(renderer);

    SaveSlot saves[3];
    LoadSaves(saves);

    AppScreen screen = AppScreen::Title;
    AppScreen optionsReturn = AppScreen::Title;
    // Original bunker main menu order (left -> right):
    // 0 = EXIT (left rifle), 1 = OPTIONS (ammo box/radio), 2 = PLAY (center M60 - DEFAULT),
    // 3 = LOAD / LEVEL SELECT (bottom-right), 4 = 3D VEHICLES / CREDITS (right clipboard)
    int menuIdx = 2;
    int pauseIdx = 0;
    int optIdx = 0;
    int selectedLevel = saves[0].used ? saves[0].level : 1;
    int vehicleIdx = 0;
    float vehYaw = 0.4f;
    float vehPitch = 0.25f;
    float uiTime = 0.0f;

    bh2::assets::Model3db curModel;
    std::unordered_map<std::string, uint32_t> curModelTex;
    auto loadVehicle = [&](int idx) {
        vehicleIdx = (idx + kNumVehicles) % kNumVehicles;
        curModel = bh2::assets::Model3db{};
        curModelTex.clear();
        std::vector<uint8_t> bytes;
        if (bh2::fs::ReadAllBytes(kVehicles[vehicleIdx].file, bytes)) {
            bh2::assets::Model3db::Parse(bytes.data(), bytes.size(), curModel);
        }
        uint32_t t = renderer.LoadTextureFile(kVehicles[vehicleIdx].tex, true);
        for (const auto& mat : curModel.materials) {
            if (!mat.diffuseMap.empty()) curModelTex[mat.diffuseMap] = t;
        }
    };

    std::unique_ptr<bh2::core::Bh2Engine> engine;
    // Fixed-timestep synchronized input state (prevents dropped presses/releases and stuck auto-fire!)
    bool engineFireDown = false;
    int pendingKey = 0;
    float aimAccumX = 0.0f;
    float aimAccumY = 0.0f;
    double accumulator = 0.0;
    u64 lastTick = armGetSystemTick();
    double tickFreq = static_cast<double>(armGetSystemTickFreq());

    auto startLevel = [&](int lvl) {
        selectedLevel = std::clamp(lvl, 1, 99);
        bh2::core::Bh2StartSettings ss = bh2::core::Bh2StartSettings::Default(selectedLevel);
        ss.WindowSize = cfg.windowSize;
        ss.MouseMode = cfg.mouseMode;
        // Invert Y is applied live in main_switch.cpp; keep engine InvertMouse=false to prevent double inversion
        ss.InvertMouse = false;
        // Keep engine sound emission active so toggling FX in Pause/Settings takes effect immediately
        ss.Sound = true;
        ss.DirectMouseAim = cfg.directAim;

        uint32_t seed = static_cast<uint32_t>(armGetSystemTick() & 0xFFFFFFFFULL);
        audio.StopMusic();
        engine = std::make_unique<bh2::core::Bh2Engine>(ss, seed);
        engine->Frame(bh2::core::Bh2FrameInput{});
        renderer.BindEngine(*engine);
        audio.Bind(*engine);
        audio.SetEnabled(cfg.fxOn);
        engineFireDown = false;
        pendingKey = 0;
        aimAccumX = 0.0f;
        aimAccumY = 0.0f;
        accumulator = 0.0;
        screen = AppScreen::Playing;
    };

    bool running = true;
    while (appletMainLoop() && running) {
        u64 now = armGetSystemTick();
        float dt = static_cast<float>(static_cast<double>(now - lastTick) / tickFreq);
        lastTick = now;
        dt = std::clamp(dt, 0.0f, 0.1f);
        uiTime += dt;

        padUpdate(&pad);
        u64 kDown = padGetButtonsDown(&pad);
        u64 kHeld = padGetButtons(&pad);

        // Global 16:9 / 4:3 toggle with Minus
        if (kDown & HidNpadButton_Minus) {
            cfg.widescreen = !cfg.widescreen;
            cfg.Save(kIniPath);
        }

        UpdateRumble(dt);
        audio.Update();

        renderer.BeginFrame(1280, 720);

        if (screen == AppScreen::Title) {
            // Authentic Beach Head 2002 Bunker Main Menu
            menuArt.DrawBunkerBg(renderer);

            // Title logo inside the bunker window opening
            if (menuArt.titulo) {
                renderer.DrawTexture(menuArt.titulo, 0.22f * 1280.0f, 0.04f * 720.0f,
                                     0.56f * 1280.0f, 0.42f * 720.0f, 0, 0, 1, 1, 1, 1, 1, 0.96f);
            }

            // Center M60 machine gun (illuminated when PLAY is highlighted)
            uint32_t gunTex = (menuIdx == 2 && menuArt.metraOn) ? menuArt.metraOn : menuArt.metraOff;
            if (gunTex) {
                renderer.DrawTexture(gunTex, 0.33f * 1280.0f, 0.497f * 720.0f,
                                     0.349f * 1280.0f, 0.503f * 720.0f);
            }

            // Highlighted bunker prop glow overlays (exact coordinates from Bh2Frontend.cs)
            if (menuIdx == 0 && menuArt.accRifle) {
                renderer.DrawTexture(menuArt.accRifle, 0.0f, 0.4479f * 720.0f, 0.17f * 1280.0f, 0.552f * 720.0f);
            } else if (menuIdx == 1 && menuArt.accRadio) {
                renderer.DrawTexture(menuArt.accRadio, 0.0f, 0.4666f * 720.0f, 0.40f * 1280.0f, 0.5333f * 720.0f);
            } else if (menuIdx == 4 && menuArt.accClipboard) {
                renderer.DrawTexture(menuArt.accClipboard, 0.8406f * 1280.0f, 0.5125f * 720.0f, 0.10f * 1280.0f, 0.2666f * 720.0f);
            }

            constexpr int kItems = 5;
            if (kDown & (HidNpadButton_Right | HidNpadButton_StickLRight | HidNpadButton_Down | HidNpadButton_StickLDown)) {
                menuIdx = (menuIdx + 1) % kItems;
                audio.PlayUiSfx(0);
            }
            if (kDown & (HidNpadButton_Left | HidNpadButton_StickLLeft | HidNpadButton_Up | HidNpadButton_StickLUp)) {
                menuIdx = (menuIdx + kItems - 1) % kItems;
                audio.PlayUiSfx(0);
            }

            // Exact normalized coordinates from Bh2Frontend.cs c[5, 4]
            struct Hotspot { float x, y, w, h; uint32_t texEn; uint32_t texVi; const char* en; const char* vi; };
            const Hotspot spots[kItems] = {
                {0.0000f, 0.8666f, 0.18f, 0.125f, menuArt.lblExitEn,    0,    "EXIT",         ""},
                {0.1650f, 0.8666f, 0.20f, 0.125f, menuArt.lblHelpEn,    0,    "OPTIONS",      ""},
                {0.4046f, 0.8666f, 0.20f, 0.125f, menuArt.lblPlayEn,    0,    "PLAY",         ""},
                {0.6891f, 0.8666f, 0.20f, 0.125f, menuArt.lblLoadEn,    0,    "SELECT LEVEL", ""},
                {0.7900f, 0.5395f, 0.20f, 0.125f, menuArt.lblCreditsEn, 0, "3D ARSENAL",   ""},
            };

            bool activate = (kDown & (HidNpadButton_A | HidNpadButton_Plus)) != 0;

            // Touch screen tap support on Switch handheld
            HidTouchScreenState touch{};
            static bool prevTouch = false;
            if (hidGetTouchScreenStates(&touch, 1) > 0 && touch.count > 0) {
                if (!prevTouch) {
                    float tx = static_cast<float>(touch.touches[0].x) / 1280.0f;
                    float ty = static_cast<float>(touch.touches[0].y) / 720.0f;
                    for (int i = 0; i < kItems; ++i) {
                        if (tx >= spots[i].x && tx <= spots[i].x + spots[i].w &&
                            ty >= spots[i].y && ty <= spots[i].y + spots[i].h) {
                            menuIdx = i;
                            activate = true;
                            break;
                        }
                    }
                }
                prevTouch = true;
            } else {
                prevTouch = false;
            }

            if (activate) {
                audio.PlayUiSfx(1);
                if (menuIdx == 0) running = false;
                else if (menuIdx == 1) { optionsReturn = AppScreen::Title; optIdx = 0; screen = AppScreen::Options; }
                else if (menuIdx == 2) startLevel(selectedLevel);
                else if (menuIdx == 3) screen = AppScreen::LevelSelect;
                else if (menuIdx == 4) { loadVehicle(vehicleIdx); screen = AppScreen::Vehicles; }
            }

            float pulse = 0.85f + 0.15f * std::sin(uiTime * 6.0f);
            for (int i = 0; i < kItems; ++i) {
                bool sel = (i == menuIdx);
                float sx = spots[i].x * 1280.0f;
                float sy = spots[i].y * 720.0f;
                float sw = spots[i].w * 1280.0f;
                float sh = spots[i].h * 720.0f;

                uint32_t lblTex = spots[i].texEn;
                // Use original artwork for EXIT & PLAY; clean tactical text for OPTIONS, SELECT LEVEL, and 3D ARSENAL
                if (lblTex && (i == 0 || i == 2)) {
                    float a = sel ? pulse : 0.72f;
                    renderer.DrawTexture(lblTex, sx, sy, sw, sh, 0, 0, 1, 1, 1.0f, 1.0f, sel ? 0.9f : 1.0f, a);
                } else {
                    float cx = sx + sw * 0.5f;
                    float cy = sy + sh * 0.30f;
                    renderer.DrawText(spots[i].en, cx, cy, sel ? 30.0f : 25.0f,
                                      sel ? 1.0f : 0.88f, sel ? 0.92f : 0.88f, sel ? 0.35f : 0.82f, sel ? pulse : 0.85f, true, true);
                }

                if (sel) {
                    renderer.DrawRect(sx + sw * 0.15f, sy + sh - 8.0f, sw * 0.70f, 4.0f, 1.0f, 0.85f, 0.25f, pulse);
                }
            }

            // Subtle Switch hint + credit at top corners
            renderer.DrawText("Port by Bonano", 24, 14, 18, 0.90f, 0.92f, 0.85f, 0.85f, false, true);
            renderer.DrawText("Left/Right: Select  |  A: Confirm  |  (-): 16:9 / 4:3",
                              1256 - loc.MeasureWidth("Left/Right: Select  |  A: Confirm  |  (-): 16:9 / 4:3", 18),
                              14, 18, 0.90f, 0.92f, 0.85f, 0.85f, false, true);
        }
        else if (screen == AppScreen::LevelSelect) {
            menuArt.DrawSubmenuFrame(renderer);
            renderer.DrawText("SELECT LEVEL", 640, 118, 40, 1.0f, 0.88f, 0.35f, 1.0f, true);

            if (kDown & (HidNpadButton_Left | HidNpadButton_StickLLeft)) { selectedLevel = std::max(1, selectedLevel - 1); audio.PlayUiSfx(0); }
            if (kDown & (HidNpadButton_Right | HidNpadButton_StickLRight)) { selectedLevel = std::min(99, selectedLevel + 1); audio.PlayUiSfx(0); }
            if (kDown & (HidNpadButton_Down | HidNpadButton_StickLDown)) { selectedLevel = std::min(99, selectedLevel + 10); audio.PlayUiSfx(0); }
            if (kDown & (HidNpadButton_Up | HidNpadButton_StickLUp)) { selectedLevel = std::max(1, selectedLevel - 10); audio.PlayUiSfx(0); }
            if (kDown & HidNpadButton_A) { audio.PlayUiSfx(1); startLevel(selectedLevel); }
            if (kDown & HidNpadButton_B) { audio.PlayUiSfx(0); screen = AppScreen::Title; }

            char buf[64];
            std::snprintf(buf, sizeof(buf), "<  LEVEL %02d  >", selectedLevel);
            renderer.DrawText(buf, 640, 290, 56, 1.0f, 1.0f, 1.0f, 1.0f, true);
            renderer.DrawText("Left/Right: ±1  |  Up/Down: ±10  |  A: Start  |  B: Back",
                              640, 520, 22, 0.90f, 0.95f, 0.88f, 0.95f, true);
        }
        else if (screen == AppScreen::Vehicles) {
            menuArt.DrawSubmenuFrame(renderer);
            if (kDown & (HidNpadButton_Left | HidNpadButton_L)) { loadVehicle(vehicleIdx - 1); audio.PlayUiSfx(0); }
            if (kDown & (HidNpadButton_Right | HidNpadButton_R)) { loadVehicle(vehicleIdx + 1); audio.PlayUiSfx(0); }
            if (kDown & HidNpadButton_B) { audio.PlayUiSfx(0); screen = AppScreen::Title; }

            HidAnalogStickState rs = padGetStickPos(&pad, 1);
            vehYaw += dt * 0.7f + (rs.x / 32768.0f) * dt * 2.5f;
            vehPitch = std::clamp(vehPitch - (rs.y / 32768.0f) * dt * 1.5f, -0.6f, 0.9f);

            renderer.DrawText("3D ARSENAL", 640, 108, 36, 1.0f, 0.88f, 0.35f, 1.0f, true);
            renderer.DrawModel3db(curModel, curModelTex, 640.0f, 355.0f, 1.0f, vehYaw, vehPitch);
            renderer.DrawText(kVehicles[vehicleIdx].nameEn,
                              640, 525, 28, 1.0f, 1.0f, 1.0f, 1.0f, true);
            renderer.DrawText("L/R: Switch  |  Right Stick: Rotate  |  B: Back",
                              640, 580, 20, 0.88f, 0.92f, 0.85f, 0.95f, true);
        }
        else if (screen == AppScreen::Options) {
            if (optionsReturn == AppScreen::Pause && engine) {
                renderer.RenderGame(*engine, cfg.widescreen, cfg.showCrosshair, cfg.filterDistantSoldiers, cfg.showRadar, uiTime, 1280, 720);
                renderer.DrawRect(0, 0, 1280, 720, 0, 0, 0, 0.74f);
            } else {
                menuArt.DrawSubmenuFrame(renderer);
            }
            renderer.DrawText("SETTINGS", 640, 92, 36, 1.0f, 0.88f, 0.35f, 1.0f, true);

            constexpr int kOpts = 9;
            if (kDown & (HidNpadButton_Down | HidNpadButton_StickLDown)) { optIdx = (optIdx + 1) % kOpts; audio.PlayUiSfx(0); }
            if (kDown & (HidNpadButton_Up | HidNpadButton_StickLUp)) { optIdx = (optIdx + kOpts - 1) % kOpts; audio.PlayUiSfx(0); }
            if (kDown & (HidNpadButton_A | HidNpadButton_Left | HidNpadButton_Right | HidNpadButton_StickLLeft | HidNpadButton_StickLRight)) {
                int dir = (kDown & (HidNpadButton_Left | HidNpadButton_StickLLeft)) ? -1 : 1;
                switch (optIdx) {
                    case 0: cfg.widescreen = !cfg.widescreen; break;
                    case 1: cfg.gyroEnabled = !cfg.gyroEnabled; break;
                    case 2: cfg.gyroScale = std::clamp(cfg.gyroScale + dir * 0.5f, 0.5f, 8.0f); break;
                    case 3: cfg.sensitivity = std::clamp(cfg.sensitivity + dir * 0.1f, 0.3f, 3.0f); break;
                    case 4: cfg.invertY = !cfg.invertY; break;
                    case 5: cfg.fxOn = !cfg.fxOn; audio.SetEnabled(cfg.fxOn); break;
                    case 6:
                        cfg.musicOn = !cfg.musicOn;
                        audio.SetMusicEnabled(cfg.musicOn);
                        if (cfg.musicOn && optionsReturn == AppScreen::Title) {
                            audio.PlayMusic("Fichas/sfx/Menu.xm", true);
                        }
                        break;
                    case 7: cfg.showCrosshair = !cfg.showCrosshair; break;
                    case 8: cfg.showRadar = !cfg.showRadar; break;
                }
                audio.PlayUiSfx(0);
                cfg.Save(kIniPath);
            }
            if (kDown & HidNpadButton_B) { audio.PlayUiSfx(0); screen = optionsReturn; }
            if ((kDown & HidNpadButton_Plus) && optionsReturn == AppScreen::Pause) { screen = AppScreen::Playing; }

            char sensBuf[32], gyroBuf[32];
            std::snprintf(sensBuf, sizeof(sensBuf), "%.1fx", cfg.sensitivity);
            std::snprintf(gyroBuf, sizeof(gyroBuf), "%.1fx", cfg.gyroScale);
            const std::string labels[kOpts] = {
                "Aspect Ratio",
                "Gyro Aiming",
                "Gyro Sensitivity",
                "Stick Sensitivity",
                "Invert Y",
                "Sound FX",
                "Menu Music",
                "Crosshair",
                "Enemy Radar",
            };
            const std::string values[kOpts] = {
                cfg.widescreen ? "16:9 Fullscreen" : "4:3 Classic",
                cfg.gyroEnabled ? "ON" : "OFF",
                gyroBuf,
                sensBuf,
                cfg.invertY ? "ON" : "OFF",
                cfg.fxOn ? "ON" : "OFF",
                cfg.musicOn ? "ON" : "OFF",
                cfg.showCrosshair ? "ON" : "OFF",
                cfg.showRadar ? "ON" : "OFF",
            };
            for (int i = 0; i < kOpts; ++i) {
                float y = 146.0f + i * 41.0f;
                bool sel = (i == optIdx);
                if (sel) {
                    renderer.DrawRect(270, y - 3, 740, 34, 0.16f, 0.42f, 0.16f, 0.85f);
                    renderer.DrawRect(270, y - 3, 6, 34, 1.0f, 0.85f, 0.25f, 1.0f);
                }
                renderer.DrawText(labels[i], 295, y, 22, sel ? 1.0f : 0.92f, sel ? 0.95f : 0.92f, sel ? 0.35f : 0.92f, 1.0f);
                renderer.DrawText(values[i], 985 - loc.MeasureWidth(values[i], 22), y, 22, 0.95f, 1.0f, 0.95f, 1.0f);
            }
            renderer.DrawText("Left/Right/A: Change  |  B: Back",
                              640, 582, 20, 0.88f, 0.92f, 0.85f, 0.95f, true);
        }
        else if (screen == AppScreen::Playing && engine) {
            if (kDown & HidNpadButton_Plus) {
                // Release fire cleanly before pausing so unpause never gets stuck firing
                if (engineFireDown) {
                    bh2::core::Bh2FrameInput rel{};
                    rel.ButtonEvent = bh2::core::Bh2ButtonEvent::Up;
                    engine->Frame(rel);
                    engineFireDown = false;
                }
                pendingKey = 0;
                aimAccumX = 0.0f;
                aimAccumY = 0.0f;
                pauseIdx = 0;
                screen = AppScreen::Pause;
            } else {
                // Read aiming from both sticks + Switch SixAxis gyro
                HidAnalogStickState ls = padGetStickPos(&pad, 0);
                HidAnalogStickState rs = padGetStickPos(&pad, 1);
                float ax = (std::fabs(rs.x) > 3000 ? rs.x / 32768.0f : 0.0f) +
                           (std::fabs(ls.x) > 3000 ? ls.x / 32768.0f : 0.0f);
                float ay = (std::fabs(rs.y) > 3000 ? rs.y / 32768.0f : 0.0f) +
                           (std::fabs(ls.y) > 3000 ? ls.y / 32768.0f : 0.0f);

                float dx = ax * 1200.0f * dt * cfg.sensitivity;
                float dy = -ay * 1200.0f * dt * cfg.sensitivity;

                if (cfg.gyroEnabled) {
                    float yawRate = 0.0f, pitchRate = 0.0f;
                    if (ReadActiveGyro(pad, sixAxis, yawRate, pitchRate)) {
                        // libnx angular_velocity is rev/s (1.0 = 360 deg/s); Bh2Engine scales AimDelta by 0.1 -> 3600.0f = 1:1 physical turn.
                        // Gentle acceleration curve gives crisp precision at slow tilt and fast flicks when sweeping across targets.
                        float mag = std::sqrt(yawRate * yawRate + pitchRate * pitchRate);
                        float accel = 1.0f + std::min(mag * 1.25f, 0.85f);
                        float gain = 3600.0f * cfg.gyroScale * accel;
                        dx += yawRate * gain * dt;
                        dy += pitchRate * gain * dt;
                    }
                }

                if (cfg.invertY) dy = -dy;

                // Accumulate aim deltas across 60Hz frames until consumed by 34.5Hz engine step
                aimAccumX += dx;
                aimAccumY += dy;

                // Latch discrete button presses so ZERO presses are ever dropped between fixed steps
                if (kDown & (HidNpadButton_R | HidNpadButton_Y)) pendingKey = ' ';
                else if (kDown & (HidNpadButton_ZL | HidNpadButton_B)) { pendingKey = 'm'; TriggerRumble(0.65f, 0.14f); }
                else if (kDown & (HidNpadButton_L | HidNpadButton_X)) pendingKey = 'f';
                else if (kDown & HidNpadButton_A) { pendingKey = 'b'; TriggerRumble(0.45f, 0.10f); }

                bool fireHeld = (kHeld & HidNpadButton_ZR) != 0;
                if (fireHeld) TriggerRumble(0.18f, 0.05f);

                accumulator += dt;
                int steps = 0;
                while (accumulator >= 0.029 && engine->Running && steps < 6) {
                    accumulator -= 0.029;

                    bh2::core::Bh2FrameInput inp{};
                    inp.AimDeltaX = aimAccumX;
                    inp.AimDeltaY = aimAccumY;
                    aimAccumX = 0.0f;
                    aimAccumY = 0.0f;
                    inp.CursorX = 320;
                    inp.CursorY = 240;

                    // Synchronize trigger state INSIDE the engine step: NEVER drops Down or Up!
                    if (fireHeld != engineFireDown) {
                        inp.ButtonEvent = fireHeld ? bh2::core::Bh2ButtonEvent::Down
                                                   : bh2::core::Bh2ButtonEvent::Up;
                        engineFireDown = fireHeld;
                    }

                    if (pendingKey != 0) {
                        inp.Key = pendingKey;
                        pendingKey = 0;
                    }

                    engine->Frame(inp);
                    audio.Apply(engine->SoundCommands);
                    ++steps;
                }

                renderer.RenderGame(*engine, cfg.widescreen, cfg.showCrosshair, cfg.filterDistantSoldiers, cfg.showRadar, uiTime, 1280, 720);

                if (!engine->Running) {
                    saves[0].used = true;
                    saves[0].level = engine->Level;
                    WriteSave(0, saves[0]);
                    screen = AppScreen::GameOver;
                }
            }
        }
        else if (screen == AppScreen::Pause && engine) {
            renderer.RenderGame(*engine, cfg.widescreen, cfg.showCrosshair, cfg.filterDistantSoldiers, cfg.showRadar, uiTime, 1280, 720);
            renderer.DrawRect(0, 0, 1280, 720, 0, 0, 0, 0.65f);
            renderer.DrawText("PAUSED", 640, 115, 44, 1.0f, 0.88f, 0.35f, 1.0f, true);

            const std::string pItems[8] = {
                "RESUME",
                "SETTINGS",
                "RESTART LEVEL",
                "UNLIMITED AMMO (1)",
                "FULL SHIELD (2)",
                "WIN LEVEL (=)",
                "SAVE PROGRESS",
                "MAIN MENU",
            };
            constexpr int kP = 8;

            if (kDown & (HidNpadButton_Down | HidNpadButton_StickLDown)) { pauseIdx = (pauseIdx + 1) % kP; audio.PlayUiSfx(0); }
            if (kDown & (HidNpadButton_Up | HidNpadButton_StickLUp)) { pauseIdx = (pauseIdx + kP - 1) % kP; audio.PlayUiSfx(0); }
            if (kDown & (HidNpadButton_B | HidNpadButton_Plus)) { audio.PlayUiSfx(0); screen = AppScreen::Playing; }
            if (kDown & HidNpadButton_A) {
                audio.PlayUiSfx(1);
                bh2::core::Bh2FrameInput ci{};
                if (pauseIdx == 0) screen = AppScreen::Playing;
                else if (pauseIdx == 1) { optionsReturn = AppScreen::Pause; optIdx = 0; screen = AppScreen::Options; }
                else if (pauseIdx == 2) startLevel(selectedLevel);
                else if (pauseIdx == 3) { ci.Key = '1'; engine->Frame(ci); screen = AppScreen::Playing; }
                else if (pauseIdx == 4) { ci.Key = '2'; engine->Frame(ci); screen = AppScreen::Playing; }
                else if (pauseIdx == 5) { ci.Key = '='; engine->Frame(ci); screen = AppScreen::Playing; }
                else if (pauseIdx == 6) {
                    saves[0].used = true;
                    saves[0].level = engine->Level;
                    WriteSave(0, saves[0]);
                    screen = AppScreen::Playing;
                }
                else if (pauseIdx == 7) {
                    audio.StopAll();
                    engine.reset();
                    audio.PlayMusic("Fichas/sfx/Menu.xm", true);
                    screen = AppScreen::Title;
                }
            }

            for (int i = 0; i < kP; ++i) {
                float y = 195.0f + i * 50.0f;
                bool sel = (i == pauseIdx);
                if (sel) {
                    renderer.DrawRect(420, y - 5, 440, 40, 0.18f, 0.42f, 0.18f, 0.88f);
                    renderer.DrawRect(420, y - 5, 6, 40, 1.0f, 0.85f, 0.25f, 1.0f);
                }
                renderer.DrawText(pItems[i], 640, y, 24, sel ? 1.0f : 0.92f, sel ? 0.95f : 0.92f, sel ? 0.35f : 0.92f, 1.0f, true);
            }
        }
        else if (screen == AppScreen::GameOver) {
            menuArt.DrawSubmenuFrame(renderer);
            renderer.DrawText("MISSION ENDED", 640, 260, 48, 1.0f, 0.45f, 0.35f, 1.0f, true);
            renderer.DrawText("A: Retry  |  B: Main Menu",
                              640, 380, 26, 0.95f, 0.95f, 0.95f, 1.0f, true);
            if (kDown & HidNpadButton_A) startLevel(selectedLevel);
            if (kDown & HidNpadButton_B) {
                audio.PlayMusic("Fichas/sfx/Menu.xm", true);
                screen = AppScreen::Title;
            }
        }

        eglSwapBuffers(g_eglDisplay, g_eglSurface);
    }

    engine.reset();
    audio.Shutdown();
    renderer.Shutdown();
    DeinitEgl();
    hidStopSixAxisSensor(sixAxis[0]);
    hidStopSixAxisSensor(sixAxis[1]);
    hidStopSixAxisSensor(sixAxis[2]);
    hidStopSixAxisSensor(sixAxis[3]);
    if (romfsOk) romfsExit();
    return 0;
}
