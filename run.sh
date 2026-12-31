#!/bin/bash
# run.sh BASE|FIX LFN LC : build sim, then run the test on FAT12, FAT16 and FAT32 with ASan and UBSan
set -e
V=$1; T=$PWD; mkdir -p w host; cd w
get() { git init -q $1; git -C $1 fetch -q --depth 1 https://github.com/apache/$2 $3; git -C $1 checkout -q FETCH_HEAD; }
get nuttx nuttx 630e49c58b9dfbd16dca3d34aeca44edf4aac173; get apps nuttx-apps 4b2873abec374e7aca41510a2a7c34e144eb26de
echo "RESULT nuttx $(git -C nuttx rev-parse HEAD)"
[ $V = FIX ] && git -C nuttx apply $T/fix.patch
# PR24600 = both commits of https://github.com/apache/nuttx/pull/24600 at a fixed commit
if [ $V = PR24600 ]; then git -C nuttx fetch -q --depth 3 https://github.com/apache/nuttx 63371ad65b1ed58f55fade44fd0f132fc2eedc99; git -C nuttx diff FETCH_HEAD~2 FETCH_HEAD -- fs/fat > $T/pr.patch; git -C nuttx apply $T/pr.patch; git -C nuttx diff --stat | sed 's/^/RESULT /'; fi
cp $T/fatren_main.c apps/examples/hello/hello_main.c
cd nuttx; ./tools/configure.sh sim:nsh >/dev/null
on()  { sed -i "/CONFIG_$1[= ]/d" .config; echo "CONFIG_$1=${2:-y}" >> .config; }
off() { sed -i "/CONFIG_$1[= ]/d" .config; echo "# CONFIG_$1 is not set" >> .config; }
on MM_UMM_CUSTOMIZE_MANAGER; on SIM_ASAN; on SIM_UBSAN; on EXAMPLES_HELLO_STACKSIZE 65536; on DRVR_MKRD; on FSUTILS_MKFATFS; off SIM_NETDEV; off COVERAGE_ALL; off COVERAGE_TOOLCHAIN; off SYSTEM_GCOV
[ $2 = 1 ] && on FAT_LFN || off FAT_LFN; [ $3 = 1 ] && on FAT_LCNAMES || off FAT_LCNAMES
make olddefconfig >/dev/null 2>&1; grep -E 'FAT_L|SIM_ASAN|DRVR_MKRD' .config | sed 's/^/RESULT /'
make -j$(nproc) > $T/build.log 2>&1 || { grep -m20 -B2 -A4 error: $T/build.log; tail -20 $T/build.log; exit 1; }
grep -i "warning.*fat\|fat.*warning" $T/build.log | sed 's/^/RESULT /' || true
if [ $V = FIX ]; then gcc -o /tmp/nxstyle tools/nxstyle.c; for f in fs/fat/fs_fat32.c fs/fat/fs_fat32.h fs/fat/fs_fat32dirent.c; do /tmp/nxstyle $f | sed 's/^/RESULT style /'; done || true; fi
cd $T; export ASAN_OPTIONS=detect_leaks=0; rc=0
for f in "12 4000" "16 20000" "32 70000"; do set -- $f; L=log-$1.txt; : > $L
  ( sleep 2; for c in "mkrd -m 7 -s 512 $2" "hello mk $1" "mount -t vfat /dev/ram7 /mnt" "hello /mnt"; do echo "$c"; sleep 2; done
    for i in $(seq 60); do grep -qa "FATREN DONE" $L && break; sleep 1; done
    for c in "umount /mnt" "mount -t hostfs -o fs=$T/host /host" "dd if=/dev/ram7 of=/host/fat$1.img bs=512"; do echo "$c"; sleep 2; done; sleep 6; echo poweroff; sleep 1 ) | timeout 120 w/nuttx/nuttx > $L 2>&1 || true
  echo "RESULT == $V FAT$1 bad $(grep -ac 'FATREN BAD' $L)"
  grep -aE "FATREN|AddressSan|runtime error|ssert|failed" $L | cut -c1-150 | awk '!/BAD (aBc|x[0-9]|many)/ || n++ < 4' | sed 's/^/RESULT /'
  if out=$(fsck.fat -vn host/fat$1.img 2>&1); then e=0; else e=$?; fi
  echo "$out" | grep -vE "^(fsck|Checking|  )|starts at|sectors/track|Media byte|^$" | head -12 | sed "s/^/RESULT fsck($e) /"
  if ! grep -qa "FATREN MKFS $1 ret 0" $L || ! grep -qa "FATREN DONE" $L || grep -qaE "FATREN BAD|AddressSan|runtime error" $L; then rc=1; fi
done
mkdir -p pc/PhotoS; printf note > pc/NoteMe.md; printf gap > pc/GapNam.md; printf inside > pc/PhotoS/In.txt
truncate -s 2048000 host/pc.img; mkfs.vfat -F 12 host/pc.img >/dev/null; mcopy -s -i host/pc.img pc/NoteMe.md pc/GapNam.md pc/PhotoS ::/
mdir -/ -i host/pc.img ::/ | grep -E "  " | sed 's/^/RESULT pc before /'
L=log-pc.txt; : > $L
( sleep 2; for c in "mkrd -m 7 -s 512 4000" "mount -t hostfs -o fs=$T/host /host" "dd if=/host/pc.img of=/dev/ram7 bs=512" "mount -t vfat /dev/ram7 /mnt" "ls -l /mnt" "hello pc" "umount /mnt" "dd if=/dev/ram7 of=/host/pcout.img bs=512"; do echo "$c"; sleep 4; done; echo poweroff; sleep 1 ) | timeout 90 w/nuttx/nuttx > $L 2>&1 || true
echo "RESULT == $V PC card bad $(grep -ac 'FATREN BAD' $L)"
grep -aE "FATREN|AddressSan|runtime error|ssert|failed" $L | cut -c1-150 | sed 's/^/RESULT /'
mdir -/ -i host/pcout.img ::/ 2>&1 | grep -E "  " | sed 's/^/RESULT pc after /'
if out=$(fsck.fat -vn host/pcout.img 2>&1); then e=0; else e=$?; fi
echo "$out" | grep -vE "^(fsck|Checking|  )|starts at|sectors/track|Media byte|^$" | sed "s/^/RESULT fsck($e) /"
if ! grep -qa "FATREN PCDONE" $L || grep -qaE "FATREN BAD|AddressSan|runtime error" $L; then rc=1; fi
echo "RESULT $V rc $rc"
[ $V != FIX ] || exit $rc
