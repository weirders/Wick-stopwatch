#!/bin/sh
# Downloads the libraries at the versions this firmware was built with.
set -e
cd "$(dirname "$0")"
mkdir -p components .deps
get() { [ -d ".deps/$1" ] || git clone -q --filter=blob:none "https://github.com/$2" ".deps/$1"; git -C ".deps/$1" checkout -q "$3"; }
get M5GFX m5stack/M5GFX 0.3.2
get M5Unified m5stack/M5Unified 0.3.2
get ArduinoJson bblanchon/ArduinoJson v7.4.2
get microlink CamM2325/microlink ebfd26ac770422f84492756efc298a11363d0f30
get cJSON DaveGamble/cJSON v1.7.19
get tinyusb espressif/tinyusb v0.21.0.6
for c in M5GFX M5Unified ArduinoJson; do ln -sfn "../.deps/$c" "components/$c"; done
# More stack for MicroLink's tasks: with ESP-IDF 6 the TLS code needs more than its author reserved.
git -C .deps/microlink checkout -q -- .
sed -i -E 's/(ML_TASK_NET_IO_STACK +)\(8/\1(12/; s/(ML_TASK_DERP_TX_STACK +)\(14/\1(20/; s/(ML_TASK_COORD_STACK +)\(12/\1(18/; s/(ML_TASK_WG_MGR_STACK +)\(8/\1(12/' \
  .deps/microlink/components/microlink/include/microlink_internal.h
# A device whose home relay is another one than ours is only reached over that one. Without this the watch does not reach a
# device behind a router from a phone's hotspot.
git -C .deps/microlink apply ../../patches/microlink-relays.patch
ln -sfn ../.deps/microlink/components/microlink components/microlink
# ESP-IDF 6 has no cJSON of its own any more, and MicroLink looks for it under this name.
mkdir -p components/espressif__cjson
cat > components/espressif__cjson/CMakeLists.txt <<'END'
idf_component_register(SRCS ../../.deps/cJSON/cJSON.c INCLUDE_DIRS ../../.deps/cJSON)
END
# Only the part of TinyUSB that makes a USB drive.
mkdir -p components/tinyusb
cat > components/tinyusb/tusb_config.h <<'END'
#pragma once
#include "esp_attr.h"
#define CFG_TUSB_OS OPT_OS_FREERTOS
#define CFG_TUSB_DEBUG 0
#define CFG_TUD_ENABLED 1
#define CFG_TUD_MAX_SPEED OPT_MODE_FULL_SPEED
#define CFG_TUD_ENDPOINT0_SIZE 64
#define CFG_TUD_MSC 1
#define CFG_TUD_MSC_EP_BUFSIZE 1024
#define CFG_TUSB_MEM_SECTION DRAM_DMA_ALIGNED_ATTR
#define CFG_TUSB_MEM_ALIGN __attribute__((aligned(4)))
END
cat > components/tinyusb/CMakeLists.txt <<'END'
set(T ../../.deps/tinyusb/src)
idf_component_register(SRCS ${T}/tusb.c ${T}/common/tusb_fifo.c ${T}/device/usbd.c ${T}/class/msc/msc_device.c
    ${T}/portable/synopsys/dwc2/dcd_dwc2.c ${T}/portable/synopsys/dwc2/dwc2_common.c
  INCLUDE_DIRS . ${T}
  REQUIRES freertos)
target_compile_options(${COMPONENT_LIB} PUBLIC -DCFG_TUSB_MCU=OPT_MCU_ESP32S3)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-type-limits)
END
echo "Components are ready."
