#!/bin/bash
# Build Touchstone.app. Needs only Apple's command line tools (xcode-select --install).
set -euo pipefail
cd "$(dirname "$0")"
export LVGL="${LVGL:-$PWD/build/lvgl}" ARCHS="${ARCHS:--arch arm64 -arch x86_64}" MIN="-mmacosx-version-min=13.0"
mkdir -p build/obj
if [[ ! -d "$LVGL/src" ]]; then git clone --quiet --depth 1 --branch v9.5.0 https://github.com/lvgl/lvgl.git "$LVGL"; fi
if [[ ! -f build/lvgl.a || conf/touchstone_conf.h -nt build/lvgl.a ]]; then
  # The map keeps the names of folders on this Mac out of the app.
  find "$LVGL/src" -name '*.c' ! -path '*/demos/*' -print0 | xargs -0 -P "$(sysctl -n hw.ncpu)" -n 6 bash -c '
    for f; do clang $ARCHS $MIN "-ffile-prefix-map=$LVGL/=lvgl/" -Iconf -I"$LVGL" -DLV_CONF_PATH=\"touchstone_conf.h\" -O1 -w -c "$f" -o "build/obj/$(printf %s "${f#"$LVGL"/}" | tr / _).o"; done' _
  rm -f build/lvgl.a; libtool -static -no_warning_for_no_symbols -o build/lvgl.a build/obj/*.o
fi
[[ "${1:-}" == library ]] && exit
app=build/Touchstone.app/Contents
rm -rf build/Touchstone.app; mkdir -p "$app/MacOS" "$app/Resources"
cp app/Info.plist "$app/"; cp -R design "$app/Resources/"; cp "$LVGL/LICENCE.txt" "$app/Resources/LVGL-LICENCE.txt"
[[ -f app/Touchstone.icns ]] && cp app/Touchstone.icns "$app/Resources/"
clang++ $ARCHS $MIN "-ffile-prefix-map=$LVGL/=lvgl/" "-ffile-prefix-map=$PWD/=" -std=c++17 -fobjc-arc -O2 -Wall -DLV_CONF_PATH=\"touchstone_conf.h\" -Iconf -I"$LVGL" app/main.mm build/lvgl.a \
  -framework Cocoa -framework Carbon -framework Network -framework Security -framework JavaScriptCore \
  -framework IOKit -framework CoreWLAN -framework CoreLocation -framework ServiceManagement -o "$app/MacOS/Touchstone"
codesign --force --sign "${SIGN_AS:--}" ${SIGN_AS:+--options runtime --timestamp} build/Touchstone.app
echo "Built build/Touchstone.app"
