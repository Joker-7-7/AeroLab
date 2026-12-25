#!/usr/bin/env bash
set -euo pipefail

cmake --install build --prefix "$PWD/build/macos"
app="$PWD/build/macos/AeroLab.app"
archive="$PWD/build/AeroLab-macos-arm64.zip"
licenses="$app/Contents/Resources/licenses"
mkdir -p "$licenses"
cp -R deps/vtk/share/licenses/VTK "$licenses/"
for license in LGPL-3.0-only.txt GPL-3.0-only.txt; do
    curl --fail --location --retry 3 --silent --show-error \
        "https://raw.githubusercontent.com/qt/qtbase/v$QT_VERSION/LICENSES/$license" \
        -o "$licenses/$license"
done

# Qt deploys optional SQL drivers whose database clients are external to the app.
find "$app/Contents/PlugIns" -path '*/sqldrivers/*.dylib' ! -name libqsqlite.dylib -delete

# Seal each framework's resources after deployment, then sign the enclosing app.
find "$app/Contents/PlugIns" "$app/Contents/Frameworks" -type f -name '*.dylib' \
    -exec codesign --force --sign - {} +
codesign --force --sign - "$app"/Contents/Frameworks/*.framework
codesign --force --sign - "$app"
ditto -c -k --keepParent "$app" "$archive"

# Launch from the ZIP with the build-time runtime directories unavailable.
test_dir="$(mktemp -d)"
pid=
cleanup() {
    if [[ -n "$pid" ]]; then
        kill "$pid" 2>/dev/null || true
        wait "$pid" 2>/dev/null || true
    fi
    if [[ -d "$test_dir/qt" ]]; then mv "$test_dir/qt" "$QT_ROOT_DIR"; fi
    if [[ -d "$test_dir/vtk" ]]; then mv "$test_dir/vtk" deps/vtk; fi
    rm -rf "$test_dir"
}
trap cleanup EXIT

ditto -x -k "$archive" "$test_dir"
app="$test_dir/AeroLab.app"
test -r "$app/Contents/Resources/examples/Nozzle.stl"
test -r "$app/Contents/Resources/examples/Manta.stl"
test "$(lipo -archs "$app/Contents/MacOS/AeroLab")" = arm64
codesign --verify --deep --strict "$app"
if ! compgen -G "$app/Contents/Frameworks/libvtkCommonCore*.dylib" >/dev/null; then
    echo "VTK is missing from the app bundle"
    otool -L "$app/Contents/MacOS/AeroLab"
    exit 1
fi
mv "$QT_ROOT_DIR" "$test_dir/qt"
mv deps/vtk "$test_dir/vtk"
env -u QT_PLUGIN_PATH -u QML_IMPORT_PATH -u QML2_IMPORT_PATH \
    -u DYLD_LIBRARY_PATH -u DYLD_FRAMEWORK_PATH \
    "$app/Contents/MacOS/AeroLab" >build/macos-launch.log 2>&1 &
pid=$!
sleep 8
if ! kill -0 "$pid" 2>/dev/null; then
    echo "AeroLab exited during the isolated launch"
    cat build/macos-launch.log
    exit 1
fi
