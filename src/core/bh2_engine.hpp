#pragma once
#include "bh2_types.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace bh2::core {

class Bh2Engine {
public:
    struct SortEntry { int TexNums = 0; int Type = 0; int Sides = 0; int VertexStart = 0; };
    struct ViewMatrix { float m1=0,m2=0,m3=0,m4=0,m5=0,m6=0,m7=0,m8=0,m9=0,tx=0,ty=0,tz=0; };

    static constexpr int END = 0;
    static constexpr int OBJECTEND = 1;
    static constexpr int COLOR = 67109376;
    static constexpr int TEXTURE = 134218496;
    static constexpr int RENDERSTATE = 201327104;
    static constexpr int BOUNDINGVOL = 268435456;
    static constexpr int SMOOTH = 335544320;
    static constexpr int SMOOTHL = 402653184;
    static constexpr int VERTICES = 469762048;
    static constexpr int TEXTURED = 536870912;
    static constexpr int TXTRALPHA = 536936448;
    static constexpr int TEXTUREDL = 603979776;
    static constexpr int SORTTXTR = 671088640;
    static constexpr int REFLECTED = 738197504;
    static constexpr int REFLECTEDL = 805306368;
    static constexpr int SORTTXTRL = 872415232;
    static constexpr int LIGHTAMBIENT = 1073743104;
    static constexpr int LIGHTDISTANT = 1140853504;
    static constexpr int LIGHTPOINT = 1207962624;
    static constexpr int LIGHTSPOT = 1275073280;
    static constexpr uint32_t CONVERTSMOOTHL = 2147483648u;
    static constexpr uint32_t CONVERTTEXTUREDL = 2415919104u;
    static constexpr int SHAPETANK = 0;
    static constexpr int SHAPEAPC = 1;
    static constexpr int SHAPEJET = 2;
    static constexpr int SHAPEBOMBER = 3;
    static constexpr int SHAPECOBRA = 4;
    static constexpr int SHAPEHELI = 5;
    static constexpr int SHAPEC130 = 6;
    static constexpr int SHAPEPARA = 7;
    static constexpr int SHAPEBOXAIR = 8;
    static constexpr int SHAPEBOXGND = 9;
    static constexpr int SUN = 0;
    static constexpr int SPOTLIGHT = 1;
    static constexpr int POINTLIGHT1 = 2;
    static constexpr int POINTLIGHT4 = 5;
    static constexpr int POINTLIGHT6 = 7;
    static constexpr int SKYD = 8;
    static constexpr int SKYN = 9;
    static constexpr int TERRAIN1 = 10;
    static constexpr int TERRAIN2 = 11;
    static constexpr int TERRAIN3 = 12;
    static constexpr int TERRAIN4 = 13;
    static constexpr int TERRAIN5 = 14;
    static constexpr int TERRAIN6 = 15;
    static constexpr int TERRAIN7 = 16;
    static constexpr int TERRAIN8 = 17;
    static constexpr int TERRAIN9 = 18;
    static constexpr int MOUNT = 19;
    static constexpr int AAMOUNT = 20;
    static constexpr int GUNL = 21;
    static constexpr int GUNR = 22;
    static constexpr int MACHINEGUN = 23;
    static constexpr int CANNON = 24;
    static constexpr int GATGUN = 25;
    static constexpr int PISTOL = 26;
    static constexpr int BOLT = 27;
    static constexpr int FLAREGUN = 28;
    static constexpr int SHELL1 = 29;
    static constexpr int SHELL6 = 34;
    static constexpr int SHELL7 = 35;
    static constexpr int SHELL8 = 36;
    static constexpr int TANKA = 37;
    static constexpr int TANKZ = 48;
    static constexpr int TURRETA = 49;
    static constexpr int TURRETZ = 60;
    static constexpr int TGUNA = 61;
    static constexpr int TGUNZ = 72;
    static constexpr int APCA = 73;
    static constexpr int APC2 = 77;
    static constexpr int APC3 = 81;
    static constexpr int APCZ = 84;
    static constexpr int ARAMPA = 85;
    static constexpr int ARAMPZ = 107;
    static constexpr int ATURRET1 = 97;
    static constexpr int ATURRET8 = 104;
    static constexpr int APCGUN1 = 105;
    static constexpr int ALAUNCHER = 109;
    static constexpr int APCGUN8 = 112;
    static constexpr int ARADAR1 = 113;
    static constexpr int ARADAR4 = 116;
    static constexpr int JETA = 117;
    static constexpr int JETZ = 132;
    static constexpr int BOMBER1 = 133;
    static constexpr int BOMBER9 = 141;
    static constexpr int COBRAA = 142;
    static constexpr int COBRAZ = 153;
    static constexpr int ROTORA = 154;
    static constexpr int ROTORZ = 165;
    static constexpr int PROPA = 166;
    static constexpr int PROPZ = 177;
    static constexpr int HEL1 = 178;
    static constexpr int HEL8 = 185;
    static constexpr int HRAMP1 = 186;
    static constexpr int HRAMP8 = 193;
    static constexpr int ROTOR1 = 194;
    static constexpr int ROTOR8 = 201;
    static constexpr int PROP1 = 202;
    static constexpr int PROP8 = 209;
    static constexpr int C130A = 210;
    static constexpr int C130Z = 217;
    static constexpr int PROPLL1 = 218;
    static constexpr int PROPLL8 = 225;
    static constexpr int PROPLM1 = 226;
    static constexpr int PROPLM8 = 233;
    static constexpr int PROPRM1 = 234;
    static constexpr int PROPRM8 = 241;
    static constexpr int PROPRR1 = 242;
    static constexpr int PROPRR8 = 249;
    static constexpr int TSHADOWA = 250;
    static constexpr int TSHADOWZ = 261;
    static constexpr int ASHADOWA = 262;
    static constexpr int ASHADOWZ = 273;
    static constexpr int CSHADOWA = 274;
    static constexpr int CSHADOWZ = 285;
    static constexpr int HSHADOWA = 286;
    static constexpr int HSHADOWZ = 293;
    static constexpr int PARACHUTEA = 294;
    static constexpr int PARACHUTEZ = 357;
    static constexpr int SOLDIERA = 358;
    static constexpr int SOLDIERZ = 453;
    static constexpr int HBOX = 454;
    static constexpr int ABOX = 458;
    static constexpr int PBOX = 462;
    static constexpr int MBOX = 466;
    static constexpr int ENDBOX = 469;
    static constexpr int MISSILEA = 470;
    static constexpr int MISSILEB = 471;
    static constexpr int MISSILEC = 472;
    static constexpr int MISSILEZ = 479;
    static constexpr int ROCKETA = 480;
    static constexpr int ROCKETZ = 495;
    static constexpr int BOMBA = 496;
    static constexpr int BOMBZ = 519;
    static constexpr int TRACER = 520;
    static constexpr int PROJECTILE = 521;
    static constexpr int FLARE = 522;
    static constexpr int SMOKEW = 523;
    static constexpr int SMOKEB = 524;
    static constexpr int EXPLODEV = 525;
    static constexpr int EXPLODEF = 526;
    static constexpr int EXPLODEA = 527;
    static constexpr int FIRE = 528;
    static constexpr int DIRTHIT = 529;
    static constexpr int BLOOD = 530;
    static constexpr int GRENADE = 531;
    static constexpr int SANDBAGS = 532;
    static constexpr int TREESDAY = 533;
    static constexpr int TREESNIGHT = 534;
    static constexpr int CROSSHAIR = 535;
    static constexpr int OBJECTFREE = 536;
    static constexpr int OBJECTCOUNT = 650;
    static constexpr int TEXTURECOUNT = 240;
    static constexpr int SHAPECOUNT = 10;
    static constexpr float GRAVITY1 = 1.0f;
    static constexpr float GRAVITY2 = 0.16f;
    static constexpr float GRAVITY3 = 3.0f;
    static constexpr float GRAVITY4 = 2.0f;
    static constexpr float DEGTORAD = 3.14159265f / 180.0f;
    static constexpr float RADTODEG = 57.29578f;
    static constexpr int HROW = 1501;
    static constexpr int HH = 8;
    static constexpr float HS = 0.05f;
    static constexpr int HOFF = 15000;
    static constexpr float TSPEED = 500.0f;
    static constexpr float TSPEEDR = 0.002f;
    static constexpr float GSPEED = 400.0f;
    static constexpr float GSPEEDR = 0.0025f;
    static constexpr float FSPEED = 200.0f;
    static constexpr float FSPEEDR = 0.005f;
    static constexpr float PSPEED = 400.0f;
    static constexpr float PSPEEDR = 0.0025f;
    static constexpr float MSPEED = 280.0f;
    static constexpr float MISSILECONE = 0.8f;
    static constexpr float MISSILETURN = 5.0f;
    static constexpr int FALLOFF = 5000;
    static constexpr int PARACOUNT = 63;
    static constexpr int NOT_PLAYING = 0;
    static constexpr float AIRSIZE = 4.0f;
    static constexpr float GROUNDSIZE = 1.5f;
    static constexpr float SPARKSIZE1 = 1.0f;
    static constexpr float SPARKSIZE2 = 2.5f;
    static constexpr float SPARKSIZE3 = 4.0f;
    static constexpr int SKYTOP = 1;
    static constexpr int SKYCYLINDER = 2;
    static constexpr int ICONS = 19;
    static constexpr int EXPLODEVTXTR = 25;
    static constexpr int EXPLODEFTXTR = 33;
    static constexpr int FLASHTXTR = 41;
    static constexpr int FLASH2TXTR = 49;
    static constexpr int EXPLODEATXTR = 65;
    static constexpr int FIRETXTR = 73;
    static constexpr int SOLDIERTXTR = 85;
    static constexpr int DIRTHITTXTR = 219;
    static constexpr int BLOODTXTR = 227;
    static constexpr int NEXTTXTR = 231;
    static constexpr int sANTIAIR = 0;
    static constexpr int sMACHINEGUN = 10;
    static constexpr int sTANK = 20;
    static constexpr int sAPC = 21;
    static constexpr int sJET = 22;
    static constexpr int sBOMBER = 23;
    static constexpr int sCOBRA = 24;
    static constexpr int sCH53 = 25;
    static constexpr int sC130 = 26;
    static constexpr int sPRIZE = 27;
    static constexpr int sMETALBIG = 28;
    static constexpr int sMETALSHORT = 29;
    static constexpr int sRICOCHT1 = 30;
    static constexpr int sRICOCHT2 = 31;
    static constexpr int sRICOCHT3 = 32;
    static constexpr int sRICOCHT4 = 33;
    static constexpr int sPISTOL = 34;
    static constexpr int sRIFLE = 36;
    static constexpr int sMISSILE = 40;
    static constexpr int sCANNONCLOSE = 42;
    static constexpr int sCANNONFAR = 44;
    static constexpr int sEXCLOSE = 46;
    static constexpr int sEXFAR = 50;
    static constexpr int sEXMUFFLE = 54;
    static constexpr int sEXHIT = 60;
    static constexpr int sEXBIG = 62;
    static constexpr int sSOLDEAD1 = 63;
    static constexpr int sSOLDEAD2 = 64;
    static constexpr int sSOLDEAD3 = 65;
    static constexpr int sSOLDEAD4 = 66;
    static constexpr int NUMBER_OF_SOUNDS = 68;
    static constexpr int CODE_INVISIBLE_BIT = 1073741824;
    static constexpr int DSBPLAY_LOOPING = 1;
    static constexpr int MaxLevelFileBytes = 1048576;

    // Runtime state & buffers
    float ty = 0.0f;
    float tz = 0.0f;
    int lightcount = 0;
    float camerax = 0.0f;
    float cameray = 0.0f;
    float cameraz = 0.0f;
    float hmapy = 0.0f;
    float flarespeed = 0.0f;
    float fmousex = 0.0f;
    float fmousey = 0.0f;
    float fmousedeltax = 0.0f;
    float fmousedeltay = 0.0f;
    float mscalex = 0.02f;
    float mscaley = 0.2f;
    float floatcount1 = 0.0f;
    float floatcount2 = 0.0f;
    float floatcount3 = 0.0f;
    float floatcount4 = 0.0f;
    float shakey = 0.0f;
    float strength = 0.0f;
    float percentage = 0.0f;
    float globalz = 0.0f;
    float bomberdir = 0.0f;
    float sxoff = 0.0f;
    float syoff = 0.0f;
    int memptr = 0;
    int polylist1 = 0;
    int polylist2 = 0;
    std::array<int, 32> lightarray{};
    int polycount = 0;
    int level = 1;
    int artillery = 0;
    int artcount = 0;
    int bombers = 0;
    int bullets = 0;
    int rounds = 0;
    int missiles = 0;
    int clip = 0;
    int ibullets = 0;
    int flares = 0;
    int hmapx = 0;
    int hmapz = 0;
    std::array<int, 10> shape{};
    int randomnumber = 0;
    int guncount = 0;
    int damage = 0;
    int framedelay = 0;
    int bitdepth = 16;
    int mousex = 0;
    int mousey = 0;
    int mousexold = 0;
    int mouseyold = 0;
    int mousedeltax = 0;
    int mousedeltay = 0;
    int mshellfifo = 29;
    int pshellfifo = 35;
    int tracerfifo = 0;
    int projfifo = 0;
    int flarefifo = 0;
    int dirtfifo = 0;
    int bloodfifo = 0;
    int parafifo = 0;
    int soldierfifo = 0;
    int rocketfifo = 0;
    int bombfifo = 0;
    int grenadefifo = 0;
    int trailwfifo = 0;
    int trailbfifo = 0;
    int smokebfifo = 120;
    int explodevfifo = 0;
    int explodeffifo = 0;
    int explodeafifo = 0;
    int flashfifo = 8;
    int flash2fifo = 16;
    int firefifo = 0;
    int hboxfifo = 0;
    int aboxfifo = 0;
    int pboxfifo = 0;
    int mboxfifo = 0;
    int aggtank = 1;
    int aggjet = 3;
    int agghelgun = 3;
    int agghelroc = 3;
    int windowsize = 640;
    int windowheight = 480;
    int framecount2 = 0;
    int framecount3 = 0;
    int framecount4 = 0;
    int framecount5 = 0;
    int framecount6 = 0;
    std::array<int, 120> smokecountw{};
    std::array<int, 156> smokecountb{};
    int aafifo = 0;
    int mgfifo = 0;
    int pistolfifo = 0;
    int riflefifo = 0;
    int missilefifo = 0;
    int ccfifo = 0;
    int cffifo = 0;
    int excfifo = 0;
    int exffifo = 0;
    int exmfifo = 0;
    int exhfifo = 0;
    int mousestate = 0;
    int daytime = 0;
    int mousemode = 0;
    int minvert = 0;
    int freezegun = 0;
    int gunmode = 0;
    int sound = 1;
    int cheat = 0;
    int train = 0;
    int launcher1 = 0;
    int launcher2 = 0;
    int altgun1 = 0;
    int altgun2 = 0;
    int gamestatus = 0;
    int buttontoggle = 0;
    int craash = 0;
    int tankdir = 0;
    int apcdir = 0;
    int jetdir = 0;
    int cobradir = 0;
    int heldir = 0;
    int c130dir = 0;
    std::array<int, 4> flarecount{};
    int hptr = 0;
    int hdata = 0;
    int SndStatus = 0;
    std::array<int, 12> SExplodeV{};
    std::array<int, 16> SExplodeF{};
    std::array<int, 32> SExplodeA{};
    std::array<int, 38> SFire{};
    std::array<int, 306> SSoldier{};
    std::array<int, 10> SDirtHit{};
    std::array<int, 10> SBlood{};
    std::array<ObjectInfo, 650> Object{};
    std::array<ExtraInfo, 650> Extra{};
    std::array<TextureInfo, 240> Texture{};
    std::array<DropInfo, 8> drop{};
    std::array<ParticleInfo, 4> Flare{};
    std::array<ParticleInfo, 80> Tracer{};
    std::array<ParticleInfo, 6> Projectile{};
    std::array<ParticleInfo, 120> SmokeW{};
    std::array<ParticleInfo, 156> SmokeB{};
    std::array<ParticleInfo, 8> ExplodeV{};
    std::array<ParticleInfo, 32> ExplodeF{};
    std::array<ParticleInfo, 8> ExplodeA{};
    std::array<ParticleInfo, 12> Fire{};
    std::array<ParticleInfo, 8> DirtHit{};
    std::array<ParticleInfo, 4> Blood{};
    std::array<ParticleInfo, 8> Grenade{};
    std::array<Word, 2097152> mem{};
    std::array<uint8_t, 2359296> hmap{};
    std::array<uint8_t, 2359296> mmap{};

    // Render / Audio / HUD interfaces
    Bh2RenderList RenderList;
    std::vector<Bh2HudItem> Hud;
    std::vector<Bh2SoundCommand> SoundCommands;
    std::array<std::shared_ptr<Bh2SoundData>, 68> SoundData{};
    std::vector<Bh2Surface> Surfaces;
    std::vector<std::string> LoadDiagnostics;
    std::vector<uint8_t> texturemem;
    std::array<int, 68> DSndBuf{};
    std::array<bool, 68> bufferPlaying{};
    std::array<bool, 68> bufferLooping{};
    std::array<double, 68> bufferCursor{};
    std::array<Bh2Light, 8> lights{};
    std::vector<std::vector<SortEntry>> buckets;
    std::vector<int> usedBuckets;
    float intersectV[64][3]{};
    std::array<float, 32> templX{};
    std::array<float, 32> templY{};
    std::array<float, 32> templZ{};
    ViewMatrix view{};
    uint32_t randomState = 1;

    // Public flags / properties
    bool RenderEnabled = true;
    bool Paused = false;
    bool Running = true;
    bool DirectMouseAim = false;
    int Level = 1;
    int64_t FrameNumber = 0;
    int LevelsAdvanced = 0;
    int DatabaseEnd = 0;
    int ScratchStart = 0;
    int ScratchGeneration = 0;
    int GuardedReads = 0;
    int rsTexNums = 0;
    int rsType = 0;
    int rsSurface = 0;
    int rsColor = 0;
    bool rsColorKey = false;
    bool rsZEnable = true;
    bool rsZWrite = true;

    Bh2Engine(const Bh2StartSettings& settings, uint32_t seed);
    void Frame(const Bh2FrameInput& input);
    void ApplyPortSettings(int newMousemode, int newMinvert, int newSound, bool directMouseAim);
    Bh2Surface* GetSurface(int id);
    Bh2Outcome Outcome() const { return {gamestatus, level}; }
    static std::string LevelFileName(int lvl);
    int rand();

private:
    static float sin(float a) { return std::sin(a); }
    static float cos(float a) { return std::cos(a); }
    static float sqrt(float a) { return a > 0.0f ? std::sqrt(a) : 0.0f; }
    static float acos(float a) { return std::acos(std::clamp(a, -1.0f, 1.0f)); }
    static float asin(float a) { return std::asin(std::clamp(a, -1.0f, 1.0f)); }
    static float fabs(float a) { return std::fabs(a); }
    static float fabs(bool a) { return a ? 1.0f : 0.0f; }
    static float floor(float a) { return std::floor(a); }
    int H(int index) const { return (index >= 0 && index < (int)hmap.size()) ? hmap[index] : 0; }
    int M(int index) const { return (index >= 0 && index < (int)mmap.size()) ? mmap[index] : 0; }
    bool ReadFile(const std::string& name, std::vector<uint8_t>& out);
    void Load(int index, const std::string& file, int fileBytes, int header, int rate, int volume, int duplicates);
    void IDirectSoundBuffer_Play(int buffer, int reserved, int priority, int flags);
    void IDirectSoundBuffer_Stop(int buffer);
    void IDirectSoundBuffer_SetVolume(int buffer, int millibels);
    void IDirectSoundBuffer_GetStatus(int buffer, int& status);
    void AdvanceAudio(double seconds);
    void Text(int x, int y, int colorref, const std::string& s);
    void Rect(float sx, float sy, float sw, float sh, int scolor);
    void Icon(int inumber, float sx, float sy);
    Bh2RasterState CurrentState() const;
    void SortPhase();
    void LoadInto(const std::string& name, int offset, int count);
    void CopyPart(const std::vector<uint8_t>& data, int offset, int count);
    int AddSurface(const std::string& file, int width, int height, int frame, bool colorKey, int unused);
    void LoadLevelCommands(const std::string& name, std::vector<LevelCommand>& out);
    void TransformLight(const ObjectInfo& o, int p, int b3);
    void QueueSorted(const ObjectInfo& o, int p, int sides);
    void Render();

    template <size_t N>
    void TransformPolys(int dataptr, const ObjectInfo& matrix, std::array<ParticleInfo, N>& particle) {
        int num = dataptr;
        int num2 = mem[num].i & 0xFF;
        num++;
        if (num2 > (int)templX.size()) num2 = (int)templX.size();
        for (int i = 0; i < num2; i++) {
            float f = mem[num].f, f2 = mem[num + 1].f, f3 = mem[num + 2].f;
            templX[i] = f * matrix.Mat1 + f2 * matrix.Mat4 + f3 * matrix.Mat7;
            templY[i] = f * matrix.Mat2 + f2 * matrix.Mat5 + f3 * matrix.Mat8;
            templZ[i] = f * matrix.Mat3 + f2 * matrix.Mat6 + f3 * matrix.Mat9;
            num += 3;
        }
        int num3 = 0;
        while (true) {
            int i2 = mem[num].i;
            if ((i2 & 0xFF) == 0) {
                int num4 = (i2 >> 8) & 0xFF;
                if (num4 == 0) break;
                num += num4;
                continue;
            }
            if (i2 == 1) break;
            int num5 = (i2 >> 8) & 0xFF;
            if (num3 >= (int)N) {
                num3++; num += num5;
                if (num5 != 0) continue;
                break;
            }
            const ParticleInfo& pi = particle[num3];
            if (pi.Visible != 1) {
                mem[num].i = i2 | 0x40000000;
            } else {
                mem[num].i = i2 & -1073741825;
                int num6 = num + 1;
                for (int j = 0; j < num2; j++) {
                    mem[num6].f = templX[j] * pi.ScaleX + pi.TranslateX;
                    mem[num6 + 1].f = templY[j] * pi.ScaleY + pi.TranslateY;
                    mem[num6 + 2].f = templZ[j] * pi.ScaleX + pi.TranslateZ;
                    num6 += 3;
                }
                for (int k = 0; k < num2; k++) {
                    mem[num6].f = pi.Shade;
                    num6 += 3;
                }
            }
            num3++; num += num5;
            if (num5 == 0) break;
        }
    }

    void DayTime();
    void FrameManager();
    void InitPS1();
    void ExplodeObjectAir(int objnumber, int pcount, float ex, float ey, float ez);
    void ExplodeObjectGround(int objnumber, int pcount, float ex, float ey, float ez);
    void ChangeColor(int obj, int newcolor);
    int Intersection(int obj, int shp, float tx, float ty, float tz, float vx, float vy, float vz, float z);
    int IntersectSoldiers(float tx, float ty, float tz, float vx, float vy, float vz, float z);
    void SoundManager();
    void BarDisplay();
    void TextDisplay();
    void ReadShapes();
    void ResetObjectRecord(int number);
    void Read3D();
    void ReadLevel();
    void resetviewmatrix();
    void setviewmatrix();
    void resetobjectmatrix(int objnumber);
    void concatmatrix(int p, int c);
    void rotatex(int objnum);
    void rotatey(int objnum);
    void rotatez(int objnum);
    void ConcatenateViewMatrix();
    void InitPS2();
    void SetInvisible(int p);
    bool IsDynamicObject(int obj);
    void ApplyTexture(int texnums, int type);
    int BoundTest(const ObjectInfo& o, int p, int sides);
    static int RoundInt(float v);
    void SoundSetup();
    void VehicleManager();
    void WeaponsManager();
    void HandleKey(char ch);
    void StopVehicleLoops();
    void HandleMouse(const Bh2FrameInput& input);
    void ReadIn(const Bh2StartSettings& s);
};

} // namespace bh2::core
