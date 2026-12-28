#!/bin/sh
# Package the native macOS app and an x64 cross-build from llvm-mingw.
set -eu
cd "$(dirname "$0")/.."
LLVM_MINGW=${LLVM_MINGW:-"$HOME/.local/opt/llvm-mingw"}
if [ ! -e "$LLVM_MINGW" ] && [ -f build/llvm.tar.xz ]; then
    echo "b4351e7d29b9b0a706802a29e9006b0c617e06608d8d781d521d463c783bf46c  build/llvm.tar.xz" | shasum -a 256 -c -
    mkdir -p "$LLVM_MINGW"
    tar -xJf build/llvm.tar.xz -C "$LLVM_MINGW" --strip-components=1
fi
for tool in llvm-strip x86_64-w64-mingw32-clang x86_64-w64-mingw32-clang++ x86_64-w64-mingw32-windres; do
    if [ ! -x "$LLVM_MINGW/bin/$tool" ]; then
        echo "Missing $LLVM_MINGW/bin/$tool. Set LLVM_MINGW to the llvm-mingw installation directory." >&2
        exit 1
    fi
done
LLVM_MINGW=$(cd "$LLVM_MINGW" && pwd -P)
export LLVM_MINGW

sh tools/macos.sh
build=build/native-win
out=dist/native
folder=AuroraMarkdown-Windows-x64
cmake -S . -B "$build" -DCMAKE_TOOLCHAIN_FILE=tools/mingw.cmake \
    -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build "$build" --parallel 4
stage=$(mktemp -d "$out/.win.XXXXXXXX")
trap 'rm -rf "$stage"' EXIT
mkdir "$stage/$folder"
cp "$build/AuroraMarkdown.exe" LICENSE resources/NOTICES.txt "$stage/$folder/"
"$LLVM_MINGW/bin/llvm-strip" "$stage/$folder/AuroraMarkdown.exe"
(cd "$stage" && zip -q -X "$folder.zip" "$folder/"*)
mv -f "$stage/$folder.zip" "$out/$folder.zip"
sh tools/source.sh
(cd "$out" && shasum -a 256 AuroraMarkdown-macOS-universal.zip "$folder.zip" AuroraMarkdown-source.zip > SHA256SUMS.txt)
