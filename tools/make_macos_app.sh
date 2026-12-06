#!/bin/sh
# Packages a finished macOS build into a double-clickable Skate.app.
#
#   tools/make_macos_app.sh [--build DIR] [--out DIR] [--game DIR]
#
#   --build  CMake build folder (default: out/build/macos-arm64-relwithdebinfo)
#   --out    where to put the result (default: out/Skate)
#   --game   your extracted game folder; written into skate1.toml as an
#            absolute path. Without it, the app looks for a game/ folder
#            next to Skate.app.
#
# Result:
#   <out>/Skate.app      the binary, runtime libraries and Vulkan/MoltenVK
#   <out>/skate1.toml    settings (from config/skate1.runtime.toml; an existing
#                        one is kept so your edits survive a rebuild)
#   <out>/game/          put your extracted game here (or use --game)
#   <out>/logs/          created on first run
#
# No game files go into the bundle. Run from the repository root.
set -eu

BUILD_DIR=out/build/macos-arm64-relwithdebinfo
OUT_DIR=out/Skate
GAME_DIR=

while [ $# -gt 0 ]; do
  case "$1" in
    --build) BUILD_DIR=$2; shift 2 ;;
    --out)   OUT_DIR=$2; shift 2 ;;
    --game)  GAME_DIR=$2; shift 2 ;;
    -h|--help) sed -n '2,19p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "unknown argument: $1 (see --help)" >&2; exit 1 ;;
  esac
done

if [ ! -f config/skate1.runtime.toml ]; then
  echo "run this from the repository root" >&2; exit 1
fi
if [ ! -x "$BUILD_DIR/skate1" ]; then
  echo "no skate1 binary in $BUILD_DIR: build the game first (see README)" >&2; exit 1
fi
if [ ! -d "$BUILD_DIR/vulkan/lib" ]; then
  echo "$BUILD_DIR/vulkan is missing: the build did not stage MoltenVK" >&2; exit 1
fi
if [ -n "$GAME_DIR" ]; then
  if [ ! -f "$GAME_DIR/default.xex" ]; then
    echo "$GAME_DIR has no default.xex: point --game at the extracted game folder" >&2; exit 1
  fi
  GAME_DIR=$(cd "$GAME_DIR" && pwd)
fi

APP="$OUT_DIR/Skate.app"
MACOS="$APP/Contents/MacOS"
RES="$APP/Contents/Resources"

mkdir -p "$OUT_DIR"
rm -rf "$APP"
mkdir -p "$MACOS" "$RES"

# The GPU plugin and librexruntime are loaded from next to the executable.
cp "$BUILD_DIR/skate1" "$MACOS/"
cp "$BUILD_DIR"/*.dylib "$MACOS/"
# The SDK also searches Contents/Resources/vulkan for the Vulkan loader and
# MoltenVK. It has to live there: codesign rejects the ICD .json under MacOS/.
# The folder is copied whole, since the .json finds MoltenVK by relative path.
cp -R "$BUILD_DIR/vulkan" "$RES/"

ICON_KEY=
if [ -f src/skate1.icns ]; then
  # Cover art is not committed; drop your own src/skate1.icns in to use it.
  cp src/skate1.icns "$RES/skate1.icns"
  ICON_KEY="    <key>CFBundleIconFile</key>
    <string>skate1</string>"
fi

VERSION=$(git describe --tags --always 2>/dev/null || echo 1.0)

cat > "$APP/Contents/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key>
    <string>Skate</string>
    <key>CFBundleDisplayName</key>
    <string>Skate</string>
    <key>CFBundleIdentifier</key>
    <string>io.github.skate1recompiled.skate1</string>
    <key>CFBundleExecutable</key>
    <string>skate1</string>
    <key>CFBundlePackageType</key>
    <string>APPL</string>
    <key>CFBundleShortVersionString</key>
    <string>$VERSION</string>
    <key>CFBundleVersion</key>
    <string>$VERSION</string>
    <key>LSApplicationCategoryType</key>
    <string>public.app-category.games</string>
    <key>NSHighResolutionCapable</key>
    <true/>
$ICON_KEY
</dict>
</plist>
EOF

# Ad-hoc signature over the whole bundle (Apple Silicon refuses unsigned code;
# the linker's per-file signatures do not cover the bundle itself).
codesign --force --deep --sign - "$APP" >/dev/null

# Settings live beside the app (the SDK reads skate1.toml from there).
CONFIG="$OUT_DIR/skate1.toml"
if [ -f "$CONFIG" ]; then
  echo "kept existing $CONFIG"
  if [ -n "$GAME_DIR" ]; then
    echo "  (--game ignored for it; edit game_data_root there if needed)"
  fi
elif [ -n "$GAME_DIR" ]; then
  # Escape characters that are special in the sed replacement.
  ESCAPED=$(printf '%s' "$GAME_DIR" | sed 's/[&|\\]/\\&/g')
  sed "s|^game_data_root = .*|game_data_root = '$ESCAPED'|" \
    config/skate1.runtime.toml > "$CONFIG"
else
  cp config/skate1.runtime.toml "$CONFIG"
fi

echo "created $APP"
if [ -z "$GAME_DIR" ] && grep -q "^game_data_root = 'game'" "$CONFIG" && [ ! -e "$OUT_DIR/game" ]; then
  echo "next: put your extracted game folder at $OUT_DIR/game (or rerun with --game DIR)"
fi
