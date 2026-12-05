#!/usr/bin/env bash
set -euo pipefail

# ==============================================================================
# Obsidian Settings — VAXP-OS Debian (.deb) Packaging Script
# ==============================================================================

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

PKG_NAME="settings"
PKG_VERSION="0.1.0"
PKG_ARCH="$(dpkg --print-architecture 2>/dev/null || echo "amd64")"
BUILD_DIR="$SCRIPT_DIR/build"
STAGE_DIR="$SCRIPT_DIR/pkg_stage/${PKG_NAME}_${PKG_VERSION}_${PKG_ARCH}"
DEB_OUT="$SCRIPT_DIR/${PKG_NAME}_${PKG_VERSION}_${PKG_ARCH}.deb"

echo "========================================================"
echo "  Packaging Obsidian Settings v${PKG_VERSION} (${PKG_ARCH})"
echo "========================================================"

# 1. Configure & Compile via Meson / Ninja
if [ ! -f "$BUILD_DIR/build.ninja" ]; then
    echo "[*] Configuring Meson build directory (prefix=/usr, buildtype=release)..."
    meson setup "$BUILD_DIR" --prefix=/usr --buildtype=release
else
    meson configure "$BUILD_DIR" --prefix=/usr
fi

echo "[*] Compiling target binary..."
meson compile -C "$BUILD_DIR"

# 2. Prepare clean Debian package staging root
echo "[*] Preparing staging tree at: $STAGE_DIR"
rm -rf "$SCRIPT_DIR/pkg_stage"
mkdir -p "$STAGE_DIR/DEBIAN"

# 3. Install Meson targets (binary, .desktop file, scalable SVG icon) into staging dir
DESTDIR="$STAGE_DIR" meson install -C "$BUILD_DIR" --no-rebuild

# Strip binary symbols to reduce package footprint
if command -v strip >/dev/null 2>&1 && [ -f "$STAGE_DIR/usr/bin/settings" ]; then
    echo "[*] Stripping debug symbols from usr/bin/settings..."
    strip --strip-unneeded "$STAGE_DIR/usr/bin/settings"
fi

# Calculate installed size in KiB for DEBIAN/control
INSTALLED_SIZE="$(du -sk "$STAGE_DIR/usr" | cut -f1)"

# 4. Generate DEBIAN/control metadata
cat > "$STAGE_DIR/DEBIAN/control" <<EOF
Package: ${PKG_NAME}
Version: ${PKG_VERSION}
Section: utils
Priority: optional
Architecture: ${PKG_ARCH}
Installed-Size: ${INSTALLED_SIZE}
Depends: libc6, libstdc++6, libgcc-s1, libdbus-1-3, libwayland-client0, libwayland-egl1, libwayland-cursor0, libpulse0, libgl1, libegl1, libglew2.2, libx11-6, libxext6, libxrandr2, libxkbcommon0, libdrm2, libgbm1, libinput10, libudev1
Maintainer: VAXP-OS Developer <developer@vaxp.org>
Homepage: https://www.vaxp.org/
Description: Obsidian System Settings for VAXP-OS
 Native C++20 GPU-accelerated system settings and control center
 built on the Nisaba Engine for VAXP-OS (Obsidian Shell & Asgard).
EOF

# 5. Generate DEBIAN/postinst & postrm hooks for desktop and icon caches
cat > "$STAGE_DIR/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = "configure" ]; then
    if command -v update-desktop-database >/dev/null 2>&1; then
        update-desktop-database -q /usr/share/applications || true
    fi
    if command -v gtk-update-icon-cache >/dev/null 2>&1; then
        gtk-update-icon-cache -q -t -f /usr/share/icons/hicolor || true
    fi
fi
EOF

cat > "$STAGE_DIR/DEBIAN/postrm" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = "remove" ] || [ "$1" = "purge" ]; then
    if command -v update-desktop-database >/dev/null 2>&1; then
        update-desktop-database -q /usr/share/applications || true
    fi
    if command -v gtk-update-icon-cache >/dev/null 2>&1; then
        gtk-update-icon-cache -q -t -f /usr/share/icons/hicolor || true
    fi
fi
EOF

chmod 0755 "$STAGE_DIR/DEBIAN/postinst" "$STAGE_DIR/DEBIAN/postrm"

# 6. Build the .deb archive
echo "[*] Building Debian package..."
dpkg-deb --root-owner-group --build "$STAGE_DIR" "$DEB_OUT"

# Clean temporary staging directory
rm -rf "$SCRIPT_DIR/pkg_stage"

echo "========================================================"
echo "[+] Package built successfully: $DEB_OUT"
echo "    Install with: sudo dpkg -i \"$DEB_OUT\""
echo "========================================================"

