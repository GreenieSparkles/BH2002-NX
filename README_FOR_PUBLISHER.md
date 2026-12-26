# 开源发布交接：AlienShooter / BH2002 汉化工作

这份交接给发布工作流用。目录里包含**汉化源码改动、字体/工具、说明、许可提示，以及实际使用的中文 NRO/NSP**；**不包含原版游戏数据**（关卡、贴图、音频、模型、存档等），用户需要自备合法的 PC 游戏拷贝。

## 目录

```
01_AlienShooter/
  localized_source/     7 个中文/UI 相关源码文件（相对 src 的路径）
  fontcn/               最终三套 960 帧中文字库 TGA
  text_zh/              中文 strings.ini + Text/*.txt
  tools/                字库生成/验证脚本
  docs_from_release/    原发布说明（含来源与署名）
  UPSTREAM_README.md     AlienShooter-NX 上游说明
02_BH2002/
  localized_source/     与原版源码相比改动/新增的 8 个文件
  docs_from_release/    原发布说明（含来源与署名）
  UPSTREAM_README.md
03_LICENSES/             两份上游许可正文
PRE_PUBLISH_CHECKLIST.md 发布前检查
```

## AlienShooter 汉化包

来源工作区：`AlienShooter-NX-src`  
基础上游：`Bonanno1234/AlienShooter-NX`（其本身基于 `siohaza/OpenGromada`）。

改动/素材核验：

- 中文解码与字形：
  - `src/ui/text_encoding.h`
  - `src/ui/gbk_font_glyphs.h`（GBK 双字节 → 字形索引表）
- 字体/UI 相关：
  - `src/gfx/graph_core.cpp`
  - `src/gfx/picture_font.cpp`
  - `src/sprite/stext.cpp`
  - `src/util/profile.cpp`
  - `src/game/map_createvid.cpp`（优先加载 `fontcn/`）
- `fontcn/` 三份最终 960 帧字库，大小与发布说明一致：
  - 001font.tga 1,013,804 B
  - 002font.tga 374,444 B
  - 003font.tga 230,444 B
- `text_zh/`：最终中文 `strings.ini` 与 71 个 `Text/*.txt`（GBK 文本）
- 字库使用 **思源黑体 Source Han Sans HW SC (SourceHanSansHWSC-VF)** 生成（来自原发布说明）。发布仓库需要一并附上 SIL OFL 1.1 许可原文；当前交接未复制字体原文件。

**许可关键点：** AlienShooter-NX 工程使用 **Sustainable Use License 1.0（非商业/个人使用）**，不是 OSI 开源许可。可以作为“源码可见、非商业”的仓库发布，包含原 LICENSE、修改声明和署名；不能称为标准开源许可。  
**文本来源：** 原发布说明写明中文文本/原始中文字库素材来自 **兰德里奥_HaoJun0823** 的汉化补丁及 PC 中文版；重新发布纯汉化文本/字库前应确认原汉化者与文本版权。原发布说明也明确提示了这一点。

## Beach Head 2002 汉化包

来源工作区：`bh2002-cn`（原版基线：`bh2002-src\BH2002-NX-1.0`）。

与原版 BH2002-NX 1.0 相比，目录内文件哈希不同的项目为：

- `assets/loc/font.tga`
- `assets/loc/glyphs.csv`
- `build_switch.py`
- `src/assets/loc.cpp`
- `src/assets/loc.hpp`
- `src/main_switch.cpp`
- `src/render/gles_renderer.cpp`

另外 `icon.jpg` 是新文件。以上 8 个文件已放入 `02_BH2002/localized_source/`（保持相对路径）。原发布说明写明文字/标题/字库部分来自中文版素材，并说明汉化者为“一个没有人看的UP主”。

**许可关键点：** BH2002-NX 1.0 是 **MIT License（Copyright (c) 2026 Bonano）**，源码修改可按 MIT 发布（保留原 LICENSE 与版权声明）。  
**但汉化资产/文本有第三方来源：** 发布说明写明部分贴图与汉化文本基于北京恒星互动数码科技发展有限公司当年发行的《抢滩登陆2002》中文版。`assets/loc/font.tga`、`glyphs.csv`、UI 文本及标题图/截图不能自动视为 MIT 覆盖；公开发布前必须确认授权，或从仓库中剔除版权不明素材。  
`docs_from_release/` 里的发布说明包含来源、署名和免责声明，建议保留以便追溯。

## 发布前必须处理

1. **不要把原版游戏数据放进仓库**：`objects.res`、贴图、WAV、音乐、地图、`.sav`、prod.keys 都属于游戏本体；仓库只包含已获要求放入的汉化 NRO/NSP 与汉化文本/字体，不包含原版游戏数据。
2. **AlienShooter 不能标为“开源许可”**：保留 Sustainable Use License 原文，按“源码可见 / 非商业”发布；同时保留 OpenGromada / AlienShooter-NX 署名。
3. **BH2002 可以 MIT，但要拆分许可范围**：
   - MIT：`src/` 中基于 BH2002-NX 的修改代码和 MIT 上游文件；
   - 不明/第三方：中文文本、旧中文版来源的贴图/标题图/字库（至少当前没有授权证明）。
4. **字库许可**：
   - AlienShooter 的 `fontcn/` 由 Source Han Sans HW SC 生成，应附上其 SIL OFL 1.1 原文；
   - BH2002 的 `font.tga`/`glyphs.csv` 来源请按原发布说明核实（含中文版素材成分，不宜直接按 MIT 发布）。
5. **文本许可**：
   - AlienShooter 文本来自 PC 中文版/兰德里奥_HaoJun0823 汉化补丁，不应擅自改成 MIT/CC0；
   - BH2002 汉化文本部分基于旧中文版，也不应擅自改成 MIT。
6. 仓库已按用户要求包含最终 NRO/NSP；仍不要包含签名工具/签名补丁/keys。

## 建议发布方式

- 建两个独立仓库（或一个 monorepo 的两个子目录）：
  - `alienshooter-nx-zh`：源码改动 + 字体生成工具/字库（OFL 说明）+ 说明；采用 Sustainable Use License；汉化文本可先以“需授权”目录排除，或联系原汉化者授权。
  - `bh2002-nx-zh`：MIT 源码改动 + 说明；部分第三方中文文本/贴图/字库若未获授权先放 exclude 列表，不进入公开仓库。
- 两者都附上 `docs_from_release/` 的来源、署名、免责声明；在 README 区分：
  - 上游引擎/移植作者（Bonano / OpenGromada 等）
  - 汉化文本/字库来源（HaoJun0823、中文版素材等）
  - 本包改动者（一个没有人看的UP主）
- 仓库包含本次交接中的源码改动、可再分发工具/字体（确认许可后）以及 `release/` 中的最终 NRO/NSP；原版游戏数据继续排除。

