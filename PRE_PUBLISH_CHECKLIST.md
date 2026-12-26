# 发布前检查清单

## 内容边界

- [ ] 仓库中没有 `*.nro` / `*.nsp` / `*.xci` / `*.nca` / `*.tik` / prod.keys
- [ ] 仓库中没有 `objects.res`、`.vid`、`.LGC`、地图、音乐、WAV、原版贴图
- [ ] 没有把 `switch/` 整包或 `output/` 构建产物提交
- [ ] `AlienShooter/text_zh/` 与 `BH2002` 的第三方汉化文本/字体已做许可确认；未确认的放排除目录
- [ ] `AlienShooter/fontcn/` 对应的 Source Han Sans OFL 许可原文已附上（本交接尚未附带）
- [ ] 没有把 `AlienShooter-NX` 写成 MIT/OSI 开源；保留 Sustainable Use License 原文
- [ ] BH2002 仓库保留 MIT LICENSE（Copyright (c) 2026 Bonano）与改动说明

## 代码/素材核对

- [ ] AlienShooter：`localized_source` 中路径与上游一致（去掉 `src/` 前缀后对应 `src/...`）
- [ ] AlienShooter：`gbk_font_glyphs.h`、`text_encoding.h`、`map_createvid.cpp`、`profile.cpp` 等中文改动齐全
- [ ] AlienShooter：`text_zh/strings.ini` 与 `text_zh/Text/` 为 GBK 文本
- [ ] AlienShooter：`fontcn/` 使用 960 帧配套版本，不能和旧版混用
- [ ] BH2002：7 个修改文件 + `icon.jpg` 与 `bh2002-cn` 一致
- [ ] BH2002：`assets/loc/font.tga`、`glyphs.csv`、标题图/文本来源已标注或排除
- [ ] 两份原发布说明已保留（含署名/免责声明/来源）

## 仓库与发布

- [ ] README 写明上游链接、修改者、汉化来源、许可、无原版素材
- [ ] .gitignore 排除游戏数据、构建产物、NRO/NSP、debug/key 文件
- [ ] Source release 与二进制 release 分开；不要因为发 NRO/NSP 而把版权素材提交进 Git
- [ ] 如需发布截图，先确认截图里使用的文字/贴图版权可接受
- [ ] 先跑一次构建/文字检查（中文显示、字体覆盖、UI 溢出），再打 tag/release
