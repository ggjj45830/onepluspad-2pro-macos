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

## 电脑路线：把主题固件写进平板 ESP（唯一可行的部署方式）

为什么平板自己不行（2027-01-02 实测，macOS 27.3.1 / 项目 1.3.0）：

- macOS 侧 UFS 驱动（NativeUfs）只把 `macos` 系统的存储发布成合成 APFS 盘；
  `diskutil`/`ioreg` 里只有 `disk2s1`(ISC)、`disk2s2`(APFS)，`macos_esp` 不是块设备，
  所以不能 `dd`、不能挂载、`mount -t msdos` 也找不到它。
- 机内「安装与更新」的 RAM 安装环境只会用官方 release 的文件重建 `UniXNU.efi`，
  不接受本地自制固件；项目文档也写明「安装从源码构建的版本 / 预置额外文件」要
  `fastboot boot` + 电脑串口（docs/BUILD.md 电脑路线）。

可行的做法：用一台电脑（Linux / macOS / Windows 的 WSL2 Ubuntu，带 platform-tools
和 python3 ≥ 3.10）通过 USB-C 接平板，跑 `device/host-deploy-esp.py`：

1. 平板进入 fastboot：`sudo boot-switch next fastboot`（或在启动菜单选 Fastboot）。
2. 电脑上：
   ```sh
   python3 device/host-deploy-esp.py --serial <平板序列号> \
       --installer-image installer.img \
       --uni-xnu /path/UniXNU.efi \
       --bmp /path/background-1.bmp --background 1 --apply
   ```
   - `installer.img` 用同版本（1.3.0）官方 release 的附件；它只在内存里跑，本身不写盘。
   - 脚本先挂载 `macos_esp`，把现有 `UniXNU.efi` 备份成 `UniXNU.prev.efi`（板级 UEFI
     加载失败时会自动回退到它）、`unixnu.toml` 备份成 `unixnu.toml.bak`；
   - 上传都走 `.NEW` 临时名 + SHA-256 核对后再改名；最后 `sync; umount; reboot`。
   - 不加 `--apply` 只打印计划；之后再切第 2 张图只要 `--uni-xnu - --bmp .../background-2.bmp --background 2`。
   - 想回纯黑：`--background off`；放坏图（先备份再换）会自动回退纯黑，不影响三系统启动。

写完后 ESP 上的文件：`EFI/UniXNU/UniXNU.efi`（主题固件）、`background.bmp`、
`unixnu.toml` 的 `[ui] background = "\\EFI\\UniXNU\\background.bmp"`，另有
`UniXNU.prev.efi` 与 `unixnu.toml.bak` 两个备份。
