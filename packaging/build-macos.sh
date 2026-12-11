#!/usr/bin/env bash
# =============================================================================
# Build Blackbug.IRC (GTK) on macOS (Intel or Apple Silicon).
#
# REQUIRES A MAC — GTK2 for macOS cannot be cross-built from Linux/Windows.
#
# HOW TO USE (on a Mac):
#   1. Install Homebrew:  https://brew.sh
#   2. From the Blackbug.IRC (GTK) source folder, run:
#        ./packaging/build-macos.sh
#   3. Output:
#        dist-mac/                      prefix with blackbug-irc + its libs
#        Blackbug.IRC.app               app bundle (self-contained dylibs)
#        Blackbug.IRC-<ver>.dmg         disk image (if create-dmg is present)
#
# Notes:
#   * Homebrew's `gtk+` formula IS GTK2 (gtk+3 is the separate formula).
#   * The .app is made self-contained with `dylibbundler` so it runs on a Mac
#     without Homebrew. For distribution outside your own machines you'd also
#     codesign + notarize (Apple Developer ID) — out of scope here.
# =============================================================================
set -euo pipefail

command -v brew >/dev/null 2>&1 || { echo "!! Homebrew required (https://brew.sh)"; exit 1; }
SRC="${1:-$PWD}"
PREFIX="$SRC/dist-mac"
BREW="$(brew --prefix)"

echo "==> Installing build dependencies (brew)…"
brew install gtk+ pkg-config meson ninja openssl@3 gettext adwaita-icon-theme dylibbundler || true
brew list create-dmg >/dev/null 2>&1 || brew install create-dmg || true

# openssl + gettext are keg-only — expose them to pkg-config/compiler
export PKG_CONFIG_PATH="$BREW/opt/openssl@3/lib/pkgconfig:${PKG_CONFIG_PATH:-}"
export PATH="$BREW/opt/gettext/bin:$PATH"

echo "==> Configuring (meson)…"
cd "$SRC"
rm -rf build-mac "$PREFIX"
meson setup build-mac \
	--buildtype=release --prefix="$PREFIX" \
	-Dgtk-frontend=true -Dtext-frontend=false -Dtheme-manager=false \
	-Dtls=enabled -Dplugin=true -Ddbus=disabled -Dlibcanberra=disabled \
	-Dwith-lua=false -Dwith-perl=false -Dwith-python=false -Dwith-sysinfo=false \
	-Dwith-checksum=true -Dwith-fishlim=true \
	-Dinstall-appdata=false

echo "==> Building…"
ninja -C build-mac
meson install -C build-mac

BIN="$(find "$PREFIX" -name 'blackbug-irc' -type f | head -1)"
[ -f "$BIN" ] || { echo "!! blackbug-irc not found after build"; exit 1; }
VER="$(grep -oE '1\.[0-9]+\.[0-9]+' "$SRC/src/common/blackbug-version.h" | head -1)"

echo "==> Building Blackbug.IRC.app…"
APP="$SRC/Blackbug.IRC.app"
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources" "$APP/Contents/libs"
cp "$BIN" "$APP/Contents/MacOS/blackbug-irc"
# icon (reuse the PNG; for a real .icns convert beforehand)
cp "$SRC/data/icons/hexchat.png" "$APP/Contents/Resources/blackbug-irc.png" 2>/dev/null || true
cat > "$APP/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>CFBundleName</key><string>Blackbug.IRC</string>
  <key>CFBundleDisplayName</key><string>Blackbug.IRC</string>
  <key>CFBundleIdentifier</key><string>org.blackbug.irc</string>
  <key>CFBundleVersion</key><string>${VER}</string>
  <key>CFBundleShortVersionString</key><string>${VER}</string>
  <key>CFBundleExecutable</key><string>blackbug-irc</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>NSHighResolutionCapable</key><true/>
</dict></plist>
PLIST

# make it self-contained: rewrite dylib paths into the bundle
if command -v dylibbundler >/dev/null 2>&1; then
	dylibbundler -od -b \
		-x "$APP/Contents/MacOS/blackbug-irc" \
		-d "$APP/Contents/libs" -p "@executable_path/../libs" || \
		echo "   (dylibbundler reported issues — bundle may still need Homebrew present)"
fi

echo "==> App bundle: $APP  (version $VER)"

# -------- optional: .dmg --------
if command -v create-dmg >/dev/null 2>&1; then
	echo "==> Building .dmg…"
	rm -f "$SRC/Blackbug.IRC-${VER}.dmg"
	create-dmg --volname "Blackbug.IRC ${VER}" --app-drop-link 420 180 \
		"$SRC/Blackbug.IRC-${VER}.dmg" "$APP" 2>/dev/null || \
		create-dmg "$SRC/Blackbug.IRC-${VER}.dmg" "$APP" || true
	echo "==> Disk image: $SRC/Blackbug.IRC-${VER}.dmg"
else
	echo "   (create-dmg not found — skipped the .dmg; the .app works as-is)"
fi
echo "==> Done."
