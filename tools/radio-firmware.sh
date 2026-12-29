#!/usr/bin/env bash
#
# SPDX-FileCopyrightText: 2026 Davide Palma
# SPDX-License-Identifier: Apache-2.0
#
# Makes firmware/radio/ of this device tree, the Wi-Fi and Bluetooth files of
# /vendor. Run it before the build.
#
#   Wi-Fi      the open firmware (open-qca9377-firmware), built here. The build
#              takes radio tables out of Samsung's closed firmware; board.bin is
#              Samsung's calibration file as it is
#   Bluetooth  patch and settings from linux-firmware
#
# Every input comes at a fixed revision and is checked. Needs curl, git, python3
# and nix (or CROSS=prefix of an Xtensa GCC, see fw/build.sh of the firmware).
set -euo pipefail
OUT=$(dirname "$(dirname "$(realpath "$0")")")/firmware/radio
VENDOR=https://raw.githubusercontent.com/Valera1978/android_vendor_samsung_gtaxllte/f6ddcc93a8e63e89aa26cf0a6e1986e464387e50/proprietary/etc/firmware
LINUX=https://gitlab.com/kernel-firmware/linux-firmware/-/raw/9a2a3333228a853a6e1f0fbb4ce0176335c337df
WIFI=https://github.com/ElDavoo/open-qca9377-firmware
WIFI_REV=9201236e4319baaaf95295cdfd6c6ca3accc9c69
NIXPKGS=https://github.com/NixOS/nixpkgs/archive/08188e72276848880a783b2a36619fe3766f3173.tar.gz

T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
get() { # URL SHA256
	curl -sfL --retry 3 -o "$T/${1##*/}" "$1" && echo "$2  $T/${1##*/}" | sha256sum -c --quiet || { echo "radio-firmware: not the expected file: $1" >&2; exit 1; }
}
get "$VENDOR/qwlan30.bin" 2144937e475a88294539ddbda75675f412fb8b62df35b8b2e540f03c1c8db5da
get "$VENDOR/otp30.bin" 96ddeec09514089edf3ea1ec7f17a05b89aff7d966946016b39f78f1229bc59b
get "$VENDOR/bdwlan30.bin" fdff4f4f7083a7f8027efe4528dc24ba04e1fdf7e3ee77fc4ddaee9a05aa5493
get "$LINUX/qca/rampatch_00230302.bin" f0f8003b8f8fd1920ba34d37059e9d1d01fafea1b8a949daeb82d3a72829ec8d
get "$LINUX/qca/nvm_00230302.bin" 3a9a4722065da671c27adb3a8eaa6c93df4787ddde490b0a2f992cc7cd19cc2b
get "$LINUX/LICENSES/NOTICE.qca" 600276e0992c8e5a85300d605fb2db6132ffcf2a21ddcfd0e8566a19e0f491c3
get "$LINUX/LICENSES/LICENSE.QualcommAtheros-ath10k" 337a55102138d7baa143ee4a4c6c91693e0113fece35d380b2a12109e8c23b3f

git init -q "$T/wifi"
git -C "$T/wifi" fetch -q --depth=1 "$WIFI" "$WIFI_REV"
git -C "$T/wifi" checkout -q FETCH_HEAD
mkdir -p "$T/wifi/out"

# the container that ath10k loads, from the two files as the vendor ships them
python3 -I - "$T" << 'END'
import struct, sys
t = sys.argv[1]
sys.path.insert(0, t + '/wifi/scripts')
import image
read = lambda n: open(f'{t}/{n}', 'rb').read()
open(t + '/stock.bin', 'wb').write(image.container([
    ('version', b'SM-T580-T580XXS5CTK1-qwlan30'), ('timestamp', struct.pack('<I', 0)),
    ('features', ((1 << 7) | (1 << 12)).to_bytes(2, 'little')),   # ignore the OTP result, protected management frames
    ('fw', read('qwlan30.bin')), ('otp', read('otp30.bin')),
    ('wmi', struct.pack('<I', 4)), ('htt', struct.pack('<I', 3))]))
END
[ -n "${CROSS:-}" ] || nix-build -I nixpkgs="$NIXPKGS" "$T/wifi/toolchain.nix" -o "$T/wifi/out/toolchain" > /dev/null
"$T/wifi/scripts/firmware" "$T/stock.bin"

rm -rf "$OUT"
mkdir -p "$OUT/ath10k/QCA9377/hw1.0" "$OUT/qca"
cp "$T/wifi/out/firmware-sdio-5.bin" "$OUT/ath10k/QCA9377/hw1.0/"
cp "$T/bdwlan30.bin" "$OUT/ath10k/QCA9377/hw1.0/board.bin"
cp "$T/wifi/LICENSE" "$OUT/LICENSE.open-qca9377-firmware"
cp "$T/rampatch_00230302.bin" "$T/nvm_00230302.bin" "$T/NOTICE.qca" "$T/LICENSE.QualcommAtheros-ath10k" "$OUT/qca/"
(cd "$OUT" && sha1sum ath10k/QCA9377/hw1.0/* qca/*.bin)
