# Beach Head 2002 — Nintendo Switch Port (BH2002-NX)

**[English](#english) | [Tiếng Việt](#tiếng-việt)**

---
<a id="english"></a>
## English
<img width="1280" height="720" alt="2026122412491500" src="https://github.com/user-attachments/assets/62d4a5ee-7508-44a1-a560-d5cc74912be2" />

Native C++20 / OpenGL ES 2.0 / libnx port of **Beach Head 2002** for the Nintendo Switch, by **Bonano**.

> **Important:** This repository contains **source code only** and includes **no copyrighted game assets** from *Beach Head 2002*. You must legally own the PC/Steam version of *Beach Head 2002* and supply your own game data files.

### Features
<img width="1280" height="720" alt="2026122414231800" src="https://github.com/user-attachments/assets/321a7dab-f496-4d4c-bb20-421677159340" />
- **Native 60 FPS OpenGL ES 2.0 Renderer** with **4x hardware MSAA**, trilinear mipmaps, RGB color-bleed sprite anti-aliasing, and `GL_CLAMP_TO_EDGE` sky/terrain seam removal.
- **Full 99-Level Campaign** + Level Select menu + 3D Arsenal model viewer.
- **16:9 Fullscreen & 4:3 Classic** aspect ratio modes (toggle anytime with `-` or in Settings).
- **Calibrated SixAxis Gyro Aiming** (optional, disabled by default; adjustable `0.5x–8.0x` sensitivity with dynamic flick acceleration) + Dual-Stick & Invert-Y support.
- **360° Tactical Enemy Radar (Minimap)** showing live soldiers, armored vehicles, aircraft, and supply crates (toggleable in Settings).
- **Full Original Audio**: All 30 WAV combat SFX, menu UI sound bank (`sonidos.dat`), and XM tracker menu music (`Menu.xm`).
- **In-Game Settings & Pause Menu** (`+`) with persistent `BH2002.ini` configuration and save support (`sdmc:/switch/BH2002-NX/saves/`).
- **Both `.nro` (Homebrew Menu) and `.nsp` (Home Menu)** supported, reading game data from `sdmc:/switch/BH2002-NX/data/` (with optional RomFS fallback).
<img width="1280" height="720" alt="2026122414225100" src="https://github.com/user-attachments/assets/6a5f7ca4-417a-485f-8c30-5e60264d3512" />
### Controls

| Action | Button / Input |
|---|---|
| Aim Turret | Left Stick / Right Stick / Optional Gyro |
| Fire Machine Gun / Cannon | `ZR` or `R` |
| Switch Weapon (MG / Cannon / Missiles) | `Y` or `L` |
| Fire Flare / Call Air Strike | `X` / `ZL` |
| Zoom / Night Vision | `A` / `B` |
| Toggle 16:9 / 4:3 | `-` (Minus) |
| Pause & In-Game Settings | `+` (Plus) |
<img width="1280" height="720" alt="2026122414225400" src="https://github.com/user-attachments/assets/b3f34e9f-a29f-44bb-be60-bdd7586668ef" />
### Installation (Prebuilt Release)

1. Download `BH2002-NX-v1.0-EN-GitHubRelease.zip` from the Releases page.
2. Copy the `switch/` folder to the root of your Switch SD card (`sdmc:/switch/BH2002-NX/`).
3. Copy the original game folders `BH2Game/` and `Fichas/` from your Steam/PC installation of *Beach Head 2002* into:
   ```text
   sdmc:/switch/BH2002-NX/data/BH2Game/
   sdmc:/switch/BH2002-NX/data/Fichas/
   ```
   *(Keep `sdmc:/switch/BH2002-NX/data/loc/font.tga` and `glyphs.csv` from the release archive for crisp UI fonts.)*
4. Launch `BH2002-NX.nro` via Homebrew Menu (Title Override / full RAM recommended), **or** install `BeachHead2002-NX-EN.nsp` (Title ID `0100424832303000`) to launch directly from the Switch Home Menu.

### Building from Source

#### Prerequisites
- [devkitPro](https://devkitpro.org/) with `devkitA64`, `libnx`, `switch-mesa`, `switch-libdrm_nouveau`, and `switch-tools`
- Python 3.10+ (and `pycryptodome` if building an `.nsp`)

#### Build `.nro`
```bash
python build_switch.py
```
Output: `release/switch/BH2002-NX/BH2002-NX.nro` and `build/BH2002-NX.elf`.

#### Build `.nsp` (Optional)
Provide your own Switch `prod.keys` (via `--keys` or `SWITCH_KEYS` env var) and a 256×256 JPEG icon (`--icon`):
```bash
# Clean NSP (reads game data from SD card):
python build_nsp.py --no-romfs --keys /path/to/prod.keys --icon /path/to/icon.jpg --out release/BeachHead2002-NX-EN.nsp

# Self-contained NSP (bundles your local data/ into RomFS):
python build_nsp.py --keys /path/to/prod.keys --icon /path/to/icon.jpg --data /path/to/data --out release/BeachHead2002-NX.nsp
```

---

<a id="tiếng-việt"></a>
## Tiếng Việt
<img width="1280" height="720" alt="2026122414240300" src="https://github.com/user-attachments/assets/de632963-2389-474a-ab5f-39b84e6c9e91" />

Bản port gốc C++20 / OpenGL ES 2.0 / libnx của tựa game **Beach Head 2002** cho Nintendo Switch, thực hiện bởi **Bonano**.

> **Lưu ý quan trọng:** Kho mã nguồn này **chỉ chứa mã nguồn** và **không kèm bất kỳ tệp tài nguyên bản quyền nào** của *Beach Head 2002*. Bạn cần sở hữu bản PC/Steam của *Beach Head 2002* và tự chép thư mục dữ liệu game vào thẻ nhớ Switch.

### Tính năng nổi bật
<img width="1280" height="720" alt="2026122414243700" src="https://github.com/user-attachments/assets/d1e57542-ccd5-474e-8bc3-d1a1b2c30207" />

- **Đồ họa OpenGL ES 2.0 60 FPS** tích hợp **khử răng cưa phần cứng 4x MSAA**, trilinear mipmaps, làm mượt viền sprite bằng RGB color-bleed và loại bỏ đường ghép bầu trời/địa hình (`GL_CLAMP_TO_EDGE`).
- **Đầy đủ 99 màn chơi**, menu **Chọn màn (Level Select)** và chế độ xem **Khí tài 3D (3D Arsenal)**.
- **Hỗ trợ tỷ lệ 16:9 Toàn màn hình & 4:3 Cổ điển** (chuyển nhanh bất cứ lúc nào bằng nút `-` hoặc trong Cài đặt).
- **Ngắm cảm biến con quay hồi chuyển (SixAxis Gyro)** đã căn chỉnh mượt mà (mặc định tắt, chỉnh độ nhạy `0.5x–8.0x` kèm gia tốc vẩy tâm), hỗ trợ Analog kép và Đảo trục Y.
- **Ra-đa địch 360° (Minimap)** hiển thị vị trí lính, xe tăng/APC, máy bay và thùng tiếp tế theo thời gian thực (bật/tắt trong Cài đặt).
- **Đầy đủ âm thanh gốc**: 30 hiệu ứng chiến đấu WAV, âm thanh menu (`sonidos.dat`) và nhạc nền menu XM (`Menu.xm`).
- **Menu Tạm dừng & Cài đặt ngay trong game** (`+`), tự lưu cấu hình `BH2002.ini` và file save tại `sdmc:/switch/BH2002-NX/saves/`.
- **Hỗ trợ cả `.nro` (Homebrew Menu) và `.nsp` (Home Menu)**, tự đọc dữ liệu game từ `sdmc:/switch/BH2002-NX/data/` (hoặc từ RomFS nếu đóng gói kèm).
<img width="1280" height="720" alt="2026122414240100" src="https://github.com/user-attachments/assets/63205974-b1af-462f-b750-b89ecbc7aa15" />

### Điều khiển

| Thao tác | Nút bấm |
|---|---|
| Ngắm bắn | Cần Analog trái / phải hoặc Gyro (tùy chọn) |
| Bắn súng máy / Pháo | `ZR` hoặc `R` |
| Đổi vũ khí (Súng máy / Pháo / Tên lửa) | `Y` hoặc `L` |
| Bắn pháo sáng / Gọi không kích | `X` / `ZL` |
| Phóng to / Kính nhìn đêm | `A` / `B` |
| Đổi tỷ lệ 16:9 / 4:3 | `-` (Minus) |
| Tạm dừng & Cài đặt trong game | `+` (Plus) |

### Hướng dẫn cài đặt (Bản dựng sẵn)

1. Tải file `BH2002-NX-v1.0-EN-GitHubRelease.zip` ở mục **Releases**.
2. Giải nén và chép thư mục `switch/` vào thư mục gốc thẻ nhớ Switch (`sdmc:/switch/BH2002-NX/`).
3. Chép 2 thư mục dữ liệu gốc `BH2Game/` và `Fichas/` từ bản PC/Steam *Beach Head 2002* của bạn vào đúng đường dẫn sau trên thẻ nhớ:
   ```text
   sdmc:/switch/BH2002-NX/data/BH2Game/
   sdmc:/switch/BH2002-NX/data/Fichas/
   ```
   *(Giữ nguyên 2 file font UI `sdmc:/switch/BH2002-NX/data/loc/font.tga` và `glyphs.csv` có sẵn trong file zip.)*
4. Mở `BH2002-NX.nro` qua Homebrew Menu (khuyên dùng chế độ Title Override / full RAM), **hoặc** cài file `BeachHead2002-NX-EN.nsp` (Title ID `0100424832303000`) qua DBI/Tinfoil/Awoo để mở thẳng từ Home Menu.
5. Vào game rồi vào setting sau đó phần language chuyển sang Tiếng Việt
<img width="1280" height="720" alt="2026122414240400" src="https://github.com/user-attachments/assets/7b196bb4-a33c-47d5-94f3-65c45bb22f7f" />

### Tự biên dịch từ mã nguồn

#### Yêu cầu
- [devkitPro](https://devkitpro.org/) gồm `devkitA64`, `libnx`, `switch-mesa`, `switch-libdrm_nouveau`, `switch-tools`
- Python 3.10+ (cài thêm `pycryptodome` nếu muốn đóng gói `.nsp`)

#### Biên dịch `.nro`
```bash
python build_switch.py
```
Kết quả: `release/switch/BH2002-NX/BH2002-NX.nro` và `build/BH2002-NX.elf`.

#### Đóng gói `.nsp` (Tùy chọn)
Cung cấp file `prod.keys` từ máy Switch của bạn (qua `--keys` hoặc biến môi trường `SWITCH_KEYS`) và ảnh icon JPEG 256×256 (`--icon`):
```bash
# NSP sạch (đọc dữ liệu game từ thẻ nhớ SD):
python build_nsp.py --no-romfs --keys /duong-dan/prod.keys --icon /duong-dan/icon.jpg --out release/BeachHead2002-NX-EN.nsp

# NSP độc lập (đóng gói luôn thư mục data/ vào RomFS):
python build_nsp.py --keys /duong-dan/prod.keys --icon /duong-dan/icon.jpg --data /duong-dan/data --out release/BeachHead2002-NX.nsp
```

---

## Credits

- **Switch Port & Enhancements:** Bonano
- **Original Game:** *Beach Head 2002* by Digital Fusion Inc.
