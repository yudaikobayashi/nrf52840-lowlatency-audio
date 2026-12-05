#!/bin/bash
# usage: tools/build.sh tx|rx [pristine]
set -e
TC=/c/ncs/toolchains/cf2149caf2
export PATH="$TC:$TC/mingw64/bin:$TC/bin:$TC/opt/bin:$TC/opt/bin/Scripts:$TC/opt/zephyr-sdk/arm-zephyr-eabi/bin:$PATH"
export PYTHONPATH="$TC/opt/bin;$TC/opt/bin/Lib;$TC/opt/bin/Lib/site-packages"
export ZEPHYR_TOOLCHAIN_VARIANT=zephyr
export ZEPHYR_SDK_INSTALL_DIR="$TC/opt/zephyr-sdk"
export ZEPHYR_BASE=/c/ncs/v2.6.0/zephyr
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
APP=$1
P=""
[ "$2" = "pristine" ] && P="-p always"
cd /c/ncs/v2.6.0
west build $P -b xiao_ble -d "$ROOT/build/$APP" "$ROOT/$APP"
ls -la "$ROOT/build/$APP/zephyr/zephyr.uf2"
