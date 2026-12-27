#!/vendor/bin/sh
#
# SPDX-FileCopyrightText: 2026 Davide Palma
# SPDX-License-Identifier: Apache-2.0
#
# The kernel loads the modem's firmware and settings from files. Both are
# copied from the tablet itself at the first start: RADIO and EFS are only read,
# and the modem changes its settings in the copy.

D=/data/vendor/modem
E=/mnt/vendor/efs
SIZE=38797312

size() { stat -c %s "$1" 2> /dev/null; }

if [ "$(size $D/firmware/modem.bin)" != $SIZE ]; then
    if [ "$(head -c 3 /dev/block/by-name/RADIO)" != TOC ]; then
        echo "no modem firmware in RADIO"
        exit 1
    fi
    dd if=/dev/block/by-name/RADIO of=$D/firmware/modem.new bs=1048576 count=37 2> /dev/null &&
        chmod 644 $D/firmware/modem.new &&
        mv $D/firmware/modem.new $D/firmware/modem.bin || exit 1
    echo "modem firmware copied"
fi

if [ "$(size $D/nv/nv_data.bin)" != 1048576 ]; then
    cp $E/nv_data.bin $E/nv_data.bin.md5 $D/nv/ || exit 1
    # the group is for the kernel
    chown radio:root $D/nv/nv_data.bin $D/nv/nv_data.bin.md5
    chmod 640 $D/nv/nv_data.bin $D/nv/nv_data.bin.md5
    echo "modem settings copied"
fi
