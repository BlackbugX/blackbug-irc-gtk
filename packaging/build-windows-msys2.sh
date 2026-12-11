#!/usr/bin/env bash
# =============================================================================
# Build Blackbug.IRC (GTK) for Windows x64 using MSYS2.
#
# HOW TO USE (on a Windows machine):
#   1. Install MSYS2 from https://www.msys2.org
#   2. Open the "MSYS2 MINGW64" shell (NOT the plain MSYS shell).
#   3. Copy the Blackbug.IRC (GTK) source there and run:
#        ./packaging/build-windows-msys2.sh
#   4. Output:
#        dist-win/                      portable folder (run blackbug-irc.exe)
#        Blackbug.IRC-<ver>-setup.exe   NSIS installer (if makensis is present)
#
# This produces a real GTK2 Windows build — the one thing that can't be
# cross-built cleanly from Linux.
# =============================================================================
set -euo pipefail

SRC="${1:-$PWD}"
PREFIX="$SRC/dist-win"
MINGW="/mingw64"

echo "==> Installing build dependencies (pacman)…"
pacman -S --needed --noconfirm \
	base-devel git \
	mingw-w64-x86_64-toolchain \
	mingw-w64-x86_64-meson mingw-w64-x86_64-ninja mingw-w64-x86_64-pkgconf \
	mingw-w64-x86_64-gtk2 mingw-w64-x86_64-openssl \
	mingw-w64-x86_64-gettext mingw-w64-x86_64-libnotify \
	mingw-w64-x86_64-gdk-pixbuf2 mingw-w64-x86_64-nsis

echo "==> Configuring (meson)…"
cd "$SRC"
rm -rf build-win "$PREFIX"
meson setup build-win \
	--buildtype=release --prefix="$PREFIX" \
	-Dgtk-frontend=true -Dtext-frontend=false -Dtheme-manager=false \
	-Dtls=enabled -Dplugin=true -Ddbus=disabled -Dlibcanberra=disabled \
	-Dwith-lua=false -Dwith-perl=false -Dwith-python=false -Dwith-sysinfo=false \
	-Dwith-checksum=true -Dwith-fishlim=true -Dwith-exec=true \
	-Dinstall-appdata=false

echo "==> Building…"
ninja -C build-win
meson install -C build-win

BIN="$PREFIX/bin/blackbug-irc.exe"
[ -f "$BIN" ] || BIN="$(find "$PREFIX" -name 'blackbug-irc.exe' | head -1)"
[ -f "$BIN" ] || { echo "!! blackbug-irc.exe not found after build"; exit 1; }
BINDIR="$(dirname "$BIN")"

echo "==> Gathering dependent DLLs from $MINGW/bin …"
# resolve the EXE's transitive DLLs that live in mingw64 and copy them in
copy_deps() {
	local target="$1"
	ldd "$target" | awk '{print $3}' | grep -iE "^${MINGW}/bin/" | while read -r dll; do
		[ -f "$dll" ] || continue
		local base; base="$(basename "$dll")"
		if [ ! -f "$BINDIR/$base" ]; then
			cp -f "$dll" "$BINDIR/"
			copy_deps "$dll"      # recurse for the DLL's own deps
		fi
	done
}
copy_deps "$BIN"

echo "==> Copying the GTK2 runtime (loaders, theme engines, schemas, icons)…"
mkdir -p "$PREFIX/lib" "$PREFIX/share/glib-2.0/schemas" "$PREFIX/share/icons"
cp -r "$MINGW/lib/gtk-2.0"        "$PREFIX/lib/"            2>/dev/null || true
cp -r "$MINGW/lib/gdk-pixbuf-2.0" "$PREFIX/lib/"            2>/dev/null || true
cp -r "$MINGW/share/icons/Adwaita" "$PREFIX/share/icons/"  2>/dev/null || true
cp -r "$MINGW/share/icons/hicolor" "$PREFIX/share/icons/"  2>/dev/null || true
cp "$MINGW/share/glib-2.0/schemas/gschemas.compiled" \
   "$PREFIX/share/glib-2.0/schemas/" 2>/dev/null || \
   glib-compile-schemas "$PREFIX/share/glib-2.0/schemas" 2>/dev/null || true
# regenerate the pixbuf loader cache with Windows-relative paths
if command -v gdk-pixbuf-query-loaders >/dev/null 2>&1; then
	( cd "$PREFIX" && GDK_PIXBUF_MODULEDIR="lib/gdk-pixbuf-2.0/2.10.0/loaders" \
		gdk-pixbuf-query-loaders > "lib/gdk-pixbuf-2.0/2.10.0/loaders.cache" ) 2>/dev/null || true
fi

VER="$(grep -oE '1\.[0-9]+\.[0-9]+' "$SRC/src/common/blackbug-version.h" | head -1)"
echo "==> Portable build ready: $PREFIX  (version $VER)"

# -------- optional: NSIS installer --------
if command -v makensis >/dev/null 2>&1; then
	echo "==> Building NSIS installer…"
	NSI="$SRC/build-win/blackbug-irc.nsi"
	cat > "$NSI" <<NSIEOF
!include "MUI2.nsh"
Name "Blackbug.IRC"
OutFile "$SRC/Blackbug.IRC-${VER}-setup.exe"
InstallDir "\$PROGRAMFILES64\\Blackbug.IRC"
RequestExecutionLevel admin
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
Section "Blackbug.IRC"
  SetOutPath "\$INSTDIR"
  File /r "$PREFIX\\*.*"
  CreateShortcut "\$SMPROGRAMS\\Blackbug.IRC.lnk" "\$INSTDIR\\bin\\blackbug-irc.exe"
  CreateShortcut "\$DESKTOP\\Blackbug.IRC.lnk" "\$INSTDIR\\bin\\blackbug-irc.exe"
  WriteUninstaller "\$INSTDIR\\uninstall.exe"
SectionEnd
Section "Uninstall"
  Delete "\$SMPROGRAMS\\Blackbug.IRC.lnk"
  Delete "\$DESKTOP\\Blackbug.IRC.lnk"
  RMDir /r "\$INSTDIR"
SectionEnd
NSIEOF
	makensis "$NSI"
	echo "==> Installer: $SRC/Blackbug.IRC-${VER}-setup.exe"
else
	echo "   (makensis not found — skipped the installer; the portable folder works as-is)"
fi
echo "==> Done."
