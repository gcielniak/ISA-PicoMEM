#!/usr/bin/env bash
# Get the external libraries at known good versions. Run once before the first build:
#   cd src && ./PrepareLibs.sh
# Then, for a PicoMEM 1.0 to 1.14 (Pico SDK 2.2.0 and GCC 15.2, PICO_SDK_PATH defined):
#   cmake -S . -B build -DPICO_BOARD=pico_w -DPICOMEM_BOARD=PICOMEM && cmake --build build -j
set -e
cd "$(dirname "$0")/lib"

get() {  # directory, url, commit
  [ -d "$1/.git" ] || git clone "$2" "$1"
  git -C "$1" checkout -q "$3"
}
get tinyusb      https://github.com/hathach/tinyusb          dae3f9a366bfcddbf9dcf1b48d7500286a849539   # 0.21.0
get rp2040-psram https://github.com/polpo/rp2040-psram       97e7539c8145c9e61186874b254ef6c349ecaeae
get tusb_xinput  https://github.com/Ryzee119/tusb_xinput     d202fcfbd6d0a1f38c7b203696ac13776b39e601

# The PicoMEM links its own TinyUSB build
sed -i.bak 's/ tinyusb)/)/' tusb_xinput/CMakeLists.txt && rm -f tusb_xinput/CMakeLists.txt.bak
