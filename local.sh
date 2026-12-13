#!/bin/sh
set -eu
export ROLLUP=/Volumes/Storage/gui_forms_integration/rollup-9a1460445
export PATH="$ROLLUP/.toolchain/llvm-23.1.7-gf1-macos-arm64-1f451cec03ff7e8f/bin:/opt/homebrew/bin:$PATH"
export GUI_FORMS_LLVM_RUNTIME=/Volumes/Storage/gui_forms_integration/san-399797694/.build/toolchain/llvm-23.1.7-macos14
output=/Volumes/Storage/scratch/atelier-01a26958
mkdir -p "$output/temp"
export TMPDIR="$output/temp"
work=${GUI_FORMS_DEVKIT_WORKSPACE:-"$HOME/Developer/work/codex-builds/retained-a8af0e693024/.build/development/consumer"}
sdk="$work/.sdk/gui-forms-sdk"
cmake -S . -B "$output" -G Ninja -DCMAKE_BUILD_TYPE=Release -DGUI_FORMS_DEVKIT_WORKSPACE="$work" -DCMAKE_TOOLCHAIN_FILE="$sdk/lib/cmake/GUIForms/llvm.cmake" -DGUI_FORMS_DEVKIT_BUILD_TESTS=OFF
cmake --build "$output" --parallel 3 --target "$@"
if [[ -x "$output/pocket_reference/pocket-reference-interface-tests" && "$*" == *pocket-reference-interface-tests* ]]; then "$output/pocket_reference/pocket-reference-interface-tests"; fi
if [[ "$*" == *gui_forms_gallery* ]]; then
  app="$output/programs/GUI.Forms Gallery.app"
  mkdir -p "$app/Contents/Resources/materials"
  cp programs/materials/*.theme.css "$app/Contents/Resources/materials/"
  mkdir -p "$output/local-gallery"
  rsync -a "$app/" "$output/local-gallery/"
  "$app/Contents/MacOS/GUI.Forms Gallery" --headless --capture "$output/smoke.png"
fi
