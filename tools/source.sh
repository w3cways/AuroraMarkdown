#!/bin/sh
# Start a fresh archive so renamed files cannot survive a previous build.
set -eu
cd "$(dirname "$0")/.."
out=dist/native
mkdir -p "$out"
tmp=$(mktemp -d "$out/.source.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT

# The package must also work outside a Git checkout. Only include public files.
for dir in assets docs resources shots src tests third_party tools; do
    if [ ! -d "$dir" ] || [ -L "$dir" ]; then
        echo "Missing or linked source directory: $dir" >&2
        exit 1
    fi
done
set -- .gitignore CMakeLists.txt README.md README.zh-CN.md CONTRIBUTING.md CHANGELOG.md LICENSE \
    assets/AuroraMarkdown.icns assets/AuroraMarkdown.ico assets/AuroraMarkdown.png \
    assets/Info.plist assets/sidebar.png assets/windows.rc \
    docs/guide.md docs/guide.zh-CN.md docs/demo.md resources/NOTICES.txt \
    shots/native-en.png shots/native-zh.png shots/split-en.png shots/split-zh.png \
    tools/bundle.sh tools/icons.sh tools/macos.sh tools/mingw.cmake tools/source.sh tools/windows.ps1
for file do
    if [ -L "$file" ] || [ ! -f "$file" ] || [ ! -s "$file" ]; then
        echo "Missing, empty or linked source package file: $file" >&2
        exit 1
    fi
done
zip -q -X "$tmp/source.zip" "$@"

# Do not follow symlinks or descend into hidden directories and build trees.
find src tests third_party \
    \( -name '.*' -o -name '[Bb]uild' -o -name '[Bb]uild-*' -o -name 'cmake-build-*' \
       -o -name CMakeFiles -o -name out -o -name dist \) -prune -o \
    -type f \( -name '*.c' -o -name '*.cpp' -o -name '*.h' -o -name '*.hpp' \
       -o -name '*.mm' -o -name '*.inc' -o -name LICENSE -o -name LICENSE.md \
       -o -name LICENSE.MIT \) -exec zip -q -X "$tmp/source.zip" {} +
mv -f "$tmp/source.zip" "$out/AuroraMarkdown-source.zip"
