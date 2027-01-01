# 启动菜单背景资产（theme-assets/）

第 1 步产出的两张无 UI 背景图与其固件 BMP 成品。本目录已被 .gitignore 排除
（单张 BMP 约 24 MB），只保留在工作副本中。

## 来源

| 文件 | 来源 | 说明 |
|---|---|---|
| `bg-1.jpg` / `bg-2.png` | 用户 2027-01-01 提供的启动菜单设计稿（1484×1060 JPEG / 1433×1024 PNG） | **原始稿带 UI**：UniXNU 标题、macOS/Android/Ubuntu 按钮卡片、倒计时、进度条，不可直接当背景 |
| `bg-1-clean.png` / `bg-2-clean.png` | 对原始稿做 erase 抹除（去掉全部 UI 元素，保留夜景、海、铁道、绣球花与人物） | 第 1 步要求的「无文字、无按钮的背景图」 |
| `background-1.bmp` / `background-2.bmp` | clean 图按面板 3392×2400 转换的 24 位 BMP | 固件可直接使用的成品 |

SHA256：

```
a24ea9382cc55ec50bb96b746b5ab38be86decd4d213b84898c56cb8eaa66df9  background-1.bmp
2cf95dc632c90831c2bf4273f18cd7f16925300ac47b65f6d4d049b18740bc91  background-2.bmp
```

## 用法（真机验收时）

1. 把选定的 BMP 复制到 ESP 的配置卷，例如 `EFI/UniXNU/background.bmp`。
2. 在 `unixnu.toml` 的 `[ui]` 段加一行：`background = "\\EFI\\UniXNU\\background.bmp"`
   （生成器 `boot/menu/config.py` 的 `generate_unixnu_toml(background=...)` 也可直接产出）。
3. 任何读取失败 / 格式不对，固件自动回退纯黑背景，不影响 macOS/Android/Ubuntu 启动
   （`PickerBmp.h` 解码失败码：truncated / not a BMP / unsupported / bad dims）。

转换命令（需 Pillow）：

```
python3 tools/make-picker-background.py <输入图> <输出.bmp> --width 3392 --height 2400
```
