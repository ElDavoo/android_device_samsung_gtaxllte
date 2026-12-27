#!/usr/bin/env bash
#
# SPDX-FileCopyrightText: 2026 Davide Palma
# SPDX-License-Identifier: Apache-2.0
#
# Makes the installable files of a build that was compiled elsewhere (GitHub
# Actions) without the files that may not be published.
#
#   assemble.sh TARGET_FILES.zip OTATOOLS.zip EXTRA KEYS OUTPUT
#
#   EXTRA   directory whose contents go into /vendor, for example
#           firmware/ath10k/QCA9377/hw1.0/{board.bin,firmware-sdio-5.bin,firmware-sdio-5-otp.bin}
#           firmware/qca/{nvm_00230302.bin,rampatch_00230302.bin}
#   KEYS    directory with the signing keys; made if it does not exist. Keep it:
#           a ROM signed with other keys cannot be updated without erasing the data.
#           "test": the test keys of Android, which everybody has. For userdebug
#           builds only: whoever has them can replace any part of the system
#
# Needs java, python3, openssl and about 15 GB next to OUTPUT.
set -euo pipefail
die() { echo "assemble: $*" >&2; exit 1; }
[ $# = 5 ] || { sed -n '6,20p' "$0"; exit 1; }
TF=$(realpath "$1"); OT=$(realpath "$2"); X=$(realpath "$3"); K=$([ "$4" = test ] && echo test || realpath -m "$4"); R=$(realpath -m "$5")
[ -s "$X/firmware/ath10k/QCA9377/hw1.0/board.bin" ] || die "no board.bin in $X: there would be no Wi-Fi"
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

# the files and their entries in the list of owners and modes, from which the image is made
python3 -I - "$TF" "$X" "$T/target_files.zip" << 'END'
import os, shutil, sys, zipfile
src, extra, dst = sys.argv[1:]
LIST = 'META/vendor_filesystem_config.txt'
new = {}
for d, _, files in os.walk(extra):
    for f in files:
        p = os.path.join(d, f)
        new['VENDOR/' + os.path.relpath(p, extra)] = p
with zipfile.ZipFile(src) as i, zipfile.ZipFile(dst, 'w', zipfile.ZIP_STORED, allowZip64=True) as o:
    names = set(i.namelist())
    lines = i.read(LIST).decode().splitlines()
    have = {l.split()[0] for l in lines if l.split()}
    for n in sorted(new):
        rel = n.replace('VENDOR/', 'vendor/', 1)
        parts = rel.split('/')
        for k in range(2, len(parts)):
            d = '/'.join(parts[:k])
            if d not in have:
                lines.append(d + ' 0 2000 755 capabilities=0x0'); have.add(d)
        if rel not in have:
            lines.append(rel + ' 0 0 644 capabilities=0x0'); have.add(rel)
    for e in i.infolist():
        # the images are made again
        if e.filename in new or e.filename.startswith('IMAGES/vendor.'):
            continue
        with i.open(e) as a, o.open(e, 'w', force_zip64=True) as b:
            if e.filename == LIST:
                b.write(('\n'.join(sorted(lines)) + '\n').encode())
            else:
                shutil.copyfileobj(a, b, 1 << 20)
    for n, p in sorted(new.items()):
        z = zipfile.ZipInfo(n, (2009, 1, 1, 0, 0, 0)); z.external_attr = 0o100644 << 16
        o.writestr(z, open(p, 'rb').read())
        print(('replaced ' if n in names else 'added ') + n)
END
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
ota_from_target_files -k "$K/releasekey" --block --backup=true "$T/signed.zip" "$R/gtaxllte-install.zip" > "$R/ota.log" 2>&1 || { tail -20 "$R/ota.log" >&2; die "no install package, see $R/ota.log"; }
python3 -I - "$T/signed.zip" "$R" << 'END'
import shutil, sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
for n in ('boot', 'recovery'):
    with z.open(f'IMAGES/{n}.img') as a, open(f'{sys.argv[2]}/gtaxllte-{n}.img', 'wb') as b:
        shutil.copyfileobj(a, b)
END
cd "$R"; sha256sum gtaxllte-boot.img gtaxllte-recovery.img gtaxllte-install.zip | tee SHA256SUMS
