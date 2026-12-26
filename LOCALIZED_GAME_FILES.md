# BH2002-NX 中文版：汉化过的游戏文件清单

> 依据：`D:\主机掌机\NSLITE\Beachhead 2002 [NSP]\BH2002-NX_中文版\` 最终发布包。这里列的是发布包内的 `switch\BH2002-NX\data\...` 中属于汉化的文件；原版游戏数据文件未放进仓库。

## 自行重制/替换/新增

| 发布包路径 | 大小 | SHA-256 | 说明 |
|---|---:|---|---|
| `loc/font.tga` | 2,097,170 | `950c200113d91172d543d739e160d5f5b80d06dd4fba4a6e07a7ec490fe41db4` | 中文字库（新字库字体） |
| `loc/glyphs.csv` | 5,449 | `c515024d4a6f35d80f16b20a8670256eb41ddc0e8a6f029e97cea909fec47c4b` | 字形表（原版 235 + 128 个汉字/符号 = 363） |
| `Fichas/TEXMENU/beachhead titulo.tga` | 262,188 | `c7ab5613b9ddce5a998981a24197b524f1a232194beb897bbf1a397a8e67f58a` | 主菜单标题贴图：BEACH HEAD 2002 → 抢滩登陆2002（重制，透明通道） |
| `BH2Game/CrosshairAlpha64x64.t24` | 12,288 | `53d32088711725ca5bedcae12820b7106e3a8e0f56790b744c2eff0e86ccc0d1` | 准星贴图：中心加 4×4 红色点 |

## 中文版按钮/菜单贴图

以下 48 个文件不是本次重新绘制，而是沿用/收集自北京恒星互动《抢滩登陆2002》中文版的菜单贴图；属于最终发布包实际使用的汉化素材，保留在 `localized_game_files/Fichas/TEXMENU/`。

**明确是按钮/菜单的贴图：**

- `Fichas/TEXMENU/play.tga` — 32,812 B — `619061c0321a7d0a88531953764340d17cdd8cd818e08925b69e04afe44853f5`
- `Fichas/TEXMENU/exit.tga` — 32,812 B — `c3c860392e86c86d202200678f605b55596f67f9d8c44874fa172a3ef7042f4d`
- `Fichas/TEXMENU/botones.tga` — 262,188 B — `d5b8f6cd22137aac8671946bd412d85ee4004f480f8d536de50ea8aedc5a9675`
- `Fichas/TEXMENU/botones interior ALPHA.tga` — 262,188 B — `65be0474990fba7155156dbb15c7a1305d441f3850fb677a3a93dbc75c7ee2da`
- `Fichas/TEXMENU/help.tga` — 32,812 B — `51b72c396682d1982734892c2b774c4c3091a1f438d49d25bf1f39d5516f9876`

**其余 TEXMENU 中文版菜单/背景/转场贴图：**

- `Fichas/TEXMENU/bordeder.tga`
- `Fichas/TEXMENU/bordeinf1.tga`
- `Fichas/TEXMENU/bordeinf2.tga`
- `Fichas/TEXMENU/bordeizq.tga`
- `Fichas/TEXMENU/bordesup1.tga`
- `Fichas/TEXMENU/bordesup2.tga`
- `Fichas/TEXMENU/credits.tga`
- `Fichas/TEXMENU/cuadrados.tga`
- `Fichas/TEXMENU/digital.tga`
- `Fichas/TEXMENU/Disclaimer.tga`
- `Fichas/TEXMENU/espejito.tga`
- `Fichas/TEXMENU/Fin01.tga`
- `Fichas/TEXMENU/fin02.tga`
- `Fichas/TEXMENU/fin03.tga`
- `Fichas/TEXMENU/fin04.tga`
- `Fichas/TEXMENU/final.tga`
- `Fichas/TEXMENU/flecha.tga`
- `Fichas/TEXMENU/flechita.tga`
- `Fichas/TEXMENU/fondo01.tga`
- `Fichas/TEXMENU/fondo02.tga`
- `Fichas/TEXMENU/fondo03.tga`
- `Fichas/TEXMENU/fondo04.tga`
- `Fichas/TEXMENU/highlight azul.tga`
- `Fichas/TEXMENU/infogrames.tga`
- `Fichas/TEXMENU/ini01.tga`
- `Fichas/TEXMENU/ini02.tga`
- `Fichas/TEXMENU/ini03.tga`
- `Fichas/TEXMENU/ini04.tga`
- `Fichas/TEXMENU/listavehiculos01.tga`
- `Fichas/TEXMENU/load game.tga`
- `Fichas/TEXMENU/menu1 file.tga`
- `Fichas/TEXMENU/menu2 opciones.tga`
- `Fichas/TEXMENU/menu2video.tga`
- `Fichas/TEXMENU/menu3 help.tga`
- `Fichas/TEXMENU/menuaudio.tga`
- `Fichas/TEXMENU/menucontrols.tga`
- `Fichas/TEXMENU/metralletaa.gif`
- `Fichas/TEXMENU/metralletaoff.pcx`
- `Fichas/TEXMENU/metralletaon.pcx`
- `Fichas/TEXMENU/metralletita.tga`
- `Fichas/TEXMENU/puertader.tga`
- `Fichas/TEXMENU/puertaizq.tga`
- `Fichas/TEXMENU/radio.tga`

## 文本在哪里

- BH2002 没有单独的 `Text\*.txt`；中文文本写入了 NRO 的源码/资源，对应源码改动见 `localized_source/src/main_switch.cpp`、`src/assets/loc.cpp`、`src/assets/loc.hpp`、`src/render/gles_renderer.cpp`。
- 上述 4 个自制品 + 48 个中文版 TEXMENU 图 = 52 个文件，全部在 `localized_game_files/`。

## 注意

- `Fichas/TEXMENU/`、中文按钮、标题图、字库（`loc/font.tga`、`loc/glyphs.csv`）、准星来自或基于旧中文版/发布包，公开再分发前需确认第三方素材授权；不是 BH2002-NX MIT 源码自动覆盖的范围。
- 原版游戏数据、NRO/NSP 之外的游戏关卡/音频/模型未放入此清单。
