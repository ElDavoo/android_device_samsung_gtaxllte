#!/usr/bin/env bash
#
# SPDX-FileCopyrightText: 2026 Davide Palma
# SPDX-License-Identifier: Apache-2.0
#
# Signs a compiled build (target_files) and makes the files that get installed.
# Runs in the CI workflow after the build.
#
#   release.sh TARGET_FILES.zip OTATOOLS.zip KEYS OUTPUT
#
#   KEYS    directory with the signing keys; made if it does not exist. Keep it:
#           a ROM signed with other keys cannot be updated without erasing the data.
#           "test": the test keys of Android, which everybody has. For userdebug
#           builds only: whoever has them can replace any part of the system
#
# Needs java, python3, openssl and about 15 GB next to OUTPUT.
set -euo pipefail
die() { echo "release: $*" >&2; exit 1; }
[ $# = 4 ] || { sed -n '6,18p' "$0"; exit 1; }
TF=$(realpath "$1"); OT=$(realpath "$2"); K=$([ "$3" = test ] && echo test || realpath -m "$3"); R=$(realpath -m "$4")
mkdir -p "$R"; T=$(mktemp -d "$R/tmp.XXXXXX"); trap 'rm -rf "$T"' EXIT
python3 -I -m zipfile -e "$OT" "$T/ota"; chmod -R u+x "$T/ota/bin"
export PATH="$T/ota/bin:$PATH" TMPDIR="$T"

if [ "$K" != test ] && [ ! -d "$K" ]; then
	(umask 077; mkdir -p "$K"
	for k in releasekey platform shared media networkstack bluetooth nfc sdk_sandbox testkey; do
		openssl genrsa -f4 -out "$T/k.pem" 4096 2> /dev/null
		openssl req -new -x509 -sha256 -key "$T/k.pem" -out "$K/$k.x509.pem" -days 10000 -subj "/CN=gtaxllte $k"
		openssl pkcs8 -in "$T/k.pem" -topk8 -outform DER -out "$K/$k.pk8" -nocrypt
		rm "$T/k.pem"
	done)
	echo "new keys in $K: keep them"
fi

# nothing is added here any more: what the tablet needs has to be in the build
python3 -I - "$TF" << 'END'
import sys, zipfile
names = set(zipfile.ZipFile(sys.argv[1]).namelist())
for n in ('ath10k/QCA9377/hw1.0/board.bin', 'ath10k/QCA9377/hw1.0/firmware-sdio-5.bin', 'qca/rampatch_00230302.bin', 'qca/nvm_00230302.bin', 's5p-mfc-v10.fw', 'open-gnss-k140.bin'):
    if 'VENDOR/firmware/' + n not in names:
        sys.exit('release: not in the build: /vendor/firmware/' + n)
END
cp "$TF" "$T/target_files.zip"; chmod u+w "$T/target_files.zip"

BUILD=$(python3 -I - "$T/target_files.zip" << 'END'
import re, sys, zipfile
print(re.search(r'^ro\.build\.type=(\w+)$', zipfile.ZipFile(sys.argv[1]).read('SYSTEM/build.prop').decode(), re.M).group(1))
END
)
if [ "$K" = test ]; then
	[ "$BUILD" != user ] || die "a user build with test keys would only look safe"
	K=$T/ota/build/make/target/product/security; [ -s "$K/testkey.pk8" ] || die "no test keys in $OT"
	cp "$K/testkey.pk8" "$T/releasekey.pk8"; cp "$K/testkey.x509.pem" "$T/releasekey.x509.pem"; K=$T
	mv "$T/target_files.zip" "$T/signed.zip"
	add_img_to_target_files -a "$T/signed.zip" > "$R/sign.log" 2>&1 || { tail -20 "$R/sign.log" >&2; die "no images, see $R/sign.log"; }
else
	sign_target_files_apks -o -d "$K" "$T/target_files.zip" "$T/signed.zip" > "$R/sign.log" 2>&1 || { tail -20 "$R/sign.log" >&2; die "signing failed, see $R/sign.log"; }
	rm "$T/target_files.zip"
fi
echo "variant: $BUILD"
ota_from_target_files -k "$K/releasekey" --block --backup=true "$T/signed.zip" "$R/gtaxllte-install.zip" > "$R/ota.log" 2>&1 || { grep -i -E 'vintf|error|missing|incompatible|not found' "$R/ota.log" | head -60 >&2; tail -20 "$R/ota.log" >&2; die "no install package, see $R/ota.log"; }
python3 -I - "$T/signed.zip" "$R" << 'END'
import shutil, sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
for n in ('boot', 'recovery'):
    with z.open(f'IMAGES/{n}.img') as a, open(f'{sys.argv[2]}/gtaxllte-{n}.img', 'wb') as b:
        shutil.copyfileobj(a, b)
END
cd "$R"; sha256sum gtaxllte-boot.img gtaxllte-recovery.img gtaxllte-install.zip | tee SHA256SUMS
