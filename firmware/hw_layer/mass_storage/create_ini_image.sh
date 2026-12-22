#!/bin/bash

# from firmware folder:
# hw_layer/mass_storage/create_ini_image.sh tunerstudio/generated/fome.ini generated/ramdisk_image.h 1088 test https://wiki.fome.tech

# fail on error
set -euo pipefail

FULL_INI=$1
H_OUTPUT=$2
FS_SIZE=$3
SHORT_BOARDNAME=$4
BOARD_SPECIFIC_URL=$5

# Where the image can't be built, write a header that tells the firmware not to embed one
if [ "$(expr substr $(uname -s) 1 6)" == "CYGWIN" ] || [ "$(expr substr $(uname -s) 1 5)" == "MINGW" ]; then
  echo No image on $(uname -s)
  echo "#define RAMDISK_INVALID" > $H_OUTPUT
  exit 0
fi

if [[ "$OSTYPE" == darwin* ]]; then
  echo "Skipping INI image creation on macOS (missing dosfstools)"
  echo "#define RAMDISK_INVALID" > $H_OUTPUT
  exit 0
fi

IMAGE=ramdisk.image

# mkfs.fat and fatlabel are privileged on some systems
PATH="$PATH:/usr/sbin"

echo "create_ini_image: ini $FULL_INI to $H_OUTPUT size $FS_SIZE for $SHORT_BOARDNAME [$BOARD_SPECIFIC_URL]"

rm -f $IMAGE $IMAGE.gz

# copy *FS_SIZE*KB of zeroes
dd if=/dev/zero of=$IMAGE bs=1024 count=$FS_SIZE

# create a FAT filesystem inside, name it "FOME EFI"
mkfs.fat $IMAGE
# labels can be no longer than 11 characters
fatlabel $IMAGE "FOME EFI"



cp hw_layer/mass_storage/filesystem_contents/README.template.txt hw_layer/mass_storage/readme.temp
echo ${BOARD_SPECIFIC_URL}       >> hw_layer/mass_storage/readme.temp

if [[ $OSTYPE == 'darwin'* ]]; then
  # Mac OS comes with Bash version 3 which is quite limiting and lack key features
  current_date='huh-MAC'
else
  bash --version
  # bash >=4.3 magic
  printf -v current_date '%(%Y-%m-%d)T' -1
  echo "create_ini_image.sh says [${current_date}]"
fi

# Put the ini inside the filesystem, without its comments and spacing: TunerStudio doesn't need them, and the image
# is compressed in to flash. Same file name as the original.
STRIPPED_DIR=$(mktemp -d)
STRIPPED_INI=$STRIPPED_DIR/$(basename $FULL_INI)
python3 -I tunerstudio/strip_ini.py $FULL_INI $STRIPPED_INI
mcopy -i $IMAGE $STRIPPED_INI ::
rm -rf $STRIPPED_DIR
# Put a readme text file in there too
mcopy -i $IMAGE hw_layer/mass_storage/readme.temp ::README-${current_date}.txt
mcopy -i $IMAGE hw_layer/mass_storage/filesystem_contents/FOME\ Wiki.url ::
mcopy -i $IMAGE hw_layer/mass_storage/filesystem_contents/FOME\ Discord.url ::
mcopy -i $IMAGE hw_layer/mass_storage/filesystem_contents/FOME\ Releases.url ::

# Compress the image as gzip with a 4 KB DEFLATE window. CompressedBlockDevice's dictionary must be at
# least the window size, and the gzip tool always uses 32 KB.
python3 -c 'import sys, zlib
c = zlib.compressobj(9, zlib.DEFLATED, 16 + 12, 9)
data = open(sys.argv[1], "rb").read()
open(sys.argv[1] + ".gz", "wb").write(c.compress(data) + c.flush())' $IMAGE
rm $IMAGE

# write out as a C array, with "static const" tacked on the front
xxd -i $IMAGE.gz \
    | cat <(echo -n "static const ") - \
    > $H_OUTPUT

rm $IMAGE.gz
exit 0
