# device/ — 真机部署工具

两张背景都要用（用户 2027-01-01 确认），`use-background.sh` 提供安装与一键切换。

## 文件

- `use-background.sh`：把 `theme-assets/background-N.bmp` 复制到已挂载 ESP 的
  `EFI/UniXNU/background.bmp`，并改写 `unixnu.toml` 的 `[ui] background` 行。
  仅文件操作：不写寄存器、不碰分区表、不重启。
- `esp/EFI/UniXNU/`：待复制到 ESP 的暂存目录（BMP 不入库，见 .gitignore）。

## 两张图对比流程（真机验收，第 5 步）

1. macOS 挂载 ESP：
   `diskutil mount` 对应 EFI 分区（或 `sudo mount -t msdos /dev/diskXs1 /Volumes/ESP`）。
2. 安装第 1 张：`./device/use-background.sh /Volumes/ESP 1` → 重启看效果。
3. 回到系统后切第 2 张：`./device/use-background.sh /Volumes/ESP 2` → 重启对比。
4. 想回纯黑：`./device/use-background.sh /Volumes/ESP off`。
5. 每次安装后脚本会打印 ESP 上 BMP 的 SHA256 前 16 位，与 theme-assets/README.md
   里记录的全量 SHA256 对照开头即可确认没传坏。

## 验收清单（对应五步计划的第 4、5 步）

- [ ] background-1：启动菜单显示海边铁道背景，文字/按钮清晰可读
- [ ] background-2：切换后显示海边近景背景
- [ ] `off` 或删除 BMP 后回退纯黑背景
- [ ] 故意放一个损坏 BMP：启动菜单回退纯黑，三系统正常启动
- [ ] 确认 `hid=1`、USB 相关启动项与背景功能互不影响
