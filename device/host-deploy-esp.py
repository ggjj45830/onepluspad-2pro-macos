#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Put the theme firmware onto the tablet's ESP from a computer over USB.

Why a computer: macOS on the tablet cannot reach macos_esp (the UFS driver
only publishes the macos store), and the on-device installer only writes
official release files. The supported path is the project's "computer
route": boot the official RAM installer with `fastboot boot installer.img`
(no partition written by the boot itself), then talk to its root shell on
the installer USB serial port and replace the EFI/UniXNU files.

What it does, in order (everything is verified by SHA-256):
  1. fastboot boot <installer.img>          (RAM installer, tablet unchanged)
  2. mount macos_esp read-write in the installer environment
  3. keep the current UniXNU.efi as UniXNU.prev.efi (board UEFI falls back to
     it if the new one fails to load) and unixnu.toml as unixnu.toml.bak
  4. upload UniXNU.efi (and background.bmp), write to .NEW, verify, rename
  5. edit [ui] background in unixnu.toml (keep / remove / leave as is)
  6. sync, umount, reboot into the new boot menu

Run it on a computer with the tablet in fastboot mode, e.g. from WSL2 Ubuntu
or any Linux/macOS with python3 >= 3.10 and Android platform-tools:

  python3 device/host-deploy-esp.py --serial <TABLET_SERIAL> \\
      --installer-image /path/to/installer.img \\
      --uni-xnu /path/to/UniXNU.efi \\
      --bmp /path/to/background-1.bmp --background 1

  # only switch the picture later (no fastboot needed? yes, still needed:
  # the installer environment is the only place that can write macos_esp):
  python3 device/host-deploy-esp.py ... --uni-xnu - --bmp .../background-2.bmp --background 2
"""
import argparse
import hashlib
import posixpath
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / 'tools/installer'))
from transport import Fastboot, Serial  # noqa: E402

ESP = '/run/esp'
DIR = ESP + '/EFI/UniXNU'
BG_REL = r'\EFI\UniXNU\background.bmp'
BG_LINE = 'background = "\\\\EFI\\\\UniXNU\\\\background.bmp"'


def digest_bytes(data):
    return hashlib.sha256(data).hexdigest()


def digest_file(path):
    with Path(path).open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def line_ending(text):
    return '\r\n' if '\r\n' in text else '\n'


def set_background(text, choice):
    """unixnu.toml TEXT with its [ui] background line set (1/2/on -> BG_LINE, off -> removed)."""
    eol = line_ending(text)
    lines = text.splitlines()
    out, in_ui, seen_ui, placed = [], False, False, False
    for line in lines:
        stripped = line.strip()
        if stripped.startswith('['):
            if in_ui and not placed and choice != 'off':
                out.append(BG_LINE)
                placed = True
            in_ui = stripped == '[ui]'
            seen_ui = seen_ui or in_ui
            out.append(line)
            continue
        if in_ui and stripped.split('=', 1)[0].strip() == 'background' and '=' in stripped:
            if choice != 'off' and not placed:
                out.append(BG_LINE)
                placed = True
            continue
        out.append(line)
    if choice == 'off':
        return eol.join(out) + eol if out else ''
    if in_ui and not placed:
        out.append(BG_LINE)
        placed = True
    if not placed:
        if not seen_ui:
            if out and out[-1].strip():
                out.append('')
            out.append('[ui]')
        out.append(BG_LINE)
    return eol.join(out) + eol


def remote_sha(serial, remote):
    out = serial.run('sha256sum ' + remote + " | cut -d' ' -f1", quiet=True)
    return out.strip().split()[0] if out.strip() else ''


def deploy_file(serial, local, remote, mode='0644'):
    """Upload LOCAL to REMOTE through a .NEW file, verified by SHA-256; skip when already identical."""
    want = digest_file(local)
    have = serial.run(f'if [ -f {remote} ]; then sha256sum {remote} | cut -d" " -f1; fi', quiet=True).strip()
    if have == want:
        print(f'= {remote}: already up to date ({want[:16]})', flush=True)
        return
    staged = remote + '.NEW'
    serial.run(f': > {staged}.part', quiet=True)
    serial.upload(local, staged + '.part')
    got = remote_sha(serial, staged + '.part')
    if got != want:
        serial.run(f'rm -f {staged}.part', quiet=True)
        raise RuntimeError(f'{remote}: upload digest {got} != {want}')
    serial.run(f'mv -f {staged}.part {staged} && sync', quiet=True)
    serial.run(f'mv -f {staged} {remote} && sync', quiet=True)
    if remote_sha(serial, remote) != want:
        raise RuntimeError(f'{remote}: digest after rename differs')
    print(f'+ {remote}: {want[:16]} ({Path(local).stat().st_size} bytes)', flush=True)


def deploy_text(serial, text, remote):
    """Write a small text file (unixnu.toml) through a temp on the host and the verified upload path."""
    import tempfile
    with tempfile.NamedTemporaryFile('wb', delete=False) as handle:
        handle.write(text.encode())
        temp = handle.name
    try:
        deploy_file(serial, temp, remote)
    finally:
        Path(temp).unlink(missing_ok=True)


def parse_args(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--serial', required=True, help='tablet serial number (fastboot getvar serialno)')
    parser.add_argument('--port', help='installer serial port (default: find it by serial)')
    parser.add_argument('--fastboot', default='fastboot', help='fastboot executable (default: fastboot)')
    parser.add_argument('--installer-image', help='installer.img of this release: fastboot boot it into RAM')
    parser.add_argument('--no-boot', action='store_true', help='tablet is already in the installer environment')
    parser.add_argument('--uni-xnu', help='UniXNU.efi to install; "-" keeps the current one')
    parser.add_argument('--bmp', help='background BMP to copy to EFI/UniXNU/background.bmp')
    parser.add_argument('--background', choices=('1', '2', 'on', 'off', 'keep'), default='keep',
                        help='[ui] background in unixnu.toml: 1/2/on (with --bmp) or off; keep leaves it')
    parser.add_argument('--apply', action='store_true', help='actually write; without it only prints the plan')
    return parser.parse_args(argv)


def main(argv=None):
    args = parse_args(argv)
    if not args.no_boot and not args.installer_image:
        sys.exit('给 --installer-image installer.img（或 --no-boot 表示已在安装环境里）')
    if args.background in ('1', '2', 'on') and not args.bmp:
        sys.exit('--background 1/2/on 需要同时给 --bmp')
    if not args.uni_xnu and not args.bmp and args.background == 'keep':
        sys.exit('没有要做的事：给 --uni-xnu、--bmp 或 --background off')

    if not args.apply:
        print('PLAN (加 --apply 才真正写入):')
        print(f'  fastboot boot {args.installer_image or "(已在安装环境)"}')
        print(f'  ESP {DIR}: 备份 UniXNU.efi -> UniXNU.prev.efi, unixnu.toml -> unixnu.toml.bak')
        if args.uni_xnu and args.uni_xnu != '-':
            print(f'  上传 {args.uni_xnu} ({digest_file(args.uni_xnu)[:16]}) -> UniXNU.efi')
        if args.bmp:
            print(f'  上传 {args.bmp} ({digest_file(args.bmp)[:16]}) -> background.bmp')
        print(f'  [ui] background: {args.background}')
        return

    if not args.no_boot:
        Fastboot(args.serial, args.fastboot).run('boot', args.installer_image)
    serial = Serial(args.port, timeout=180, serial=args.serial)
    try:
        print(serial.run('installer-device inspect'))

        # One shell line brings up the read-write ESP; every step checks its own result.
        setup = (
            'dev=$(readlink -f /dev/disk/by-partlabel/macos_esp); '
            'disk=$(readlink /dev/disk/by-partlabel/super); disk=${disk%%[0-9]*}; '
            'blockdev --setrw "$disk" && '
            'mkdir -p ' + ESP + ' && '
            '(fsck.fat -a "$dev" || [ $? -eq 1 ]) && '
            'mount -t vfat -w -o dirsync "$dev" ' + ESP + ' && '
            'touch ' + ESP + '/.rwt && rm -f ' + ESP + '/.rwt && '
            'echo ESP_OK'
        )
        out = serial.run(setup)
        if 'ESP_OK' not in out:
            raise RuntimeError('macos_esp did not mount read-write: ' + out)

        print(serial.run(f'ls -la {DIR}; sha256sum {DIR}/UniXNU.efi {DIR}/unixnu.toml'))
        old_efi = remote_sha(serial, DIR + '/UniXNU.efi')

        # Keep the current working boot manager as the fallback the board UEFI picks on load failure.
        if old_efi:
            serial.run(f'cp -f {DIR}/UniXNU.efi {DIR}/UniXNU.prev.efi && sync')
            if remote_sha(serial, DIR + '/UniXNU.prev.efi') != old_efi:
                raise RuntimeError('backup UniXNU.prev.efi digest differs')
            print(f'  backup UniXNU.prev.efi = {old_efi[:16]} (current, known-good)', flush=True)
        toml_remote = DIR + '/unixnu.toml'
        toml_text = serial.run(f'cat {toml_remote}')
        serial.run(f'cp -f {toml_remote} {toml_remote}.bak && sync')
        print('  backup unixnu.toml.bak', flush=True)

        if args.uni_xnu and args.uni_xnu != '-':
            deploy_file(serial, args.uni_xnu, DIR + '/UniXNU.efi')
        if args.bmp:
            deploy_file(serial, args.bmp, DIR + '/background.bmp')

        if args.background == 'off':
            new_text = set_background(toml_text, 'off')
            deploy_text(serial, new_text, toml_remote)
        elif args.background in ('1', '2', 'on'):
            if toml_text != set_background(toml_text, 'on'):
                deploy_text(serial, set_background(toml_text, 'on'), toml_remote)
            else:
                print('= unixnu.toml: [ui] background already set', flush=True)

        print(serial.run(f'ls -la {DIR}; sha256sum {DIR}/UniXNU.efi {DIR}/UniXNU.prev.efi '
                         f'{DIR}/background.bmp {DIR}/unixnu.toml 2>/dev/null; '
                         f'grep -n -E "^\\[|background" {toml_remote}'))
        serial.run(f'sync; umount {ESP}; echo BOOTING_DONE; reboot')
        print('已写入并重启；平板应回到 macOS。启动菜单应显示新背景；坏图会自动回退纯黑。')
    finally:
        serial.close()


if __name__ == '__main__':
    main()
