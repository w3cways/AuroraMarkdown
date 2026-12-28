#!/bin/sh
# Universal app for macOS 14 and later. Only ship the native target's resources.
set -eu
cd "$(dirname "$0")/.."
build=build/native-mac
out=dist/native
app=AuroraMarkdown.app
archive=AuroraMarkdown-macOS-universal.zip
cmake -S . -B "$build" -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0 -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build "$build" --parallel 4
ctest --test-dir "$build" --output-on-failure

mkdir -p "$out"
stage=$(mktemp -d "$out/.mac.XXXXXXXX")
trap 'rm -rf "$stage"' EXIT
contents="$stage/$app/Contents"
mkdir -p "$contents/MacOS" "$contents/Resources"
cp "$build/$app/Contents/Info.plist" "$contents/"
cp "$build/$app/Contents/MacOS/AuroraMarkdown" "$contents/MacOS/"
cp assets/AuroraMarkdown.icns assets/sidebar.png LICENSE resources/NOTICES.txt "$contents/Resources/"
lipo "$contents/MacOS/AuroraMarkdown" -verify_arch arm64 x86_64
codesign --force --sign - --timestamp=none "$stage/$app"
codesign --verify --strict --verbose=2 "$stage/$app"
ditto -c -k --keepParent --noextattr --norsrc "$stage/$app" "$stage/$archive"
if [ -d "$out/$app" ]; then
    mv "$out/$app" "$stage/previous.app"
fi
mv "$stage/$app" "$out/$app"
mv -f "$stage/$archive" "$out/$archive"
