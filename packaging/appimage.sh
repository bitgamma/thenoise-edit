#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
set -euo pipefail

cmake --install build --prefix AppDir/usr
cp LICENSE AppDir/
echo "$VERSION" > AppDir/VERSION
test -x AppDir/usr/bin/noise-edit
/usr/bin/python3 - <<'PY'
from PIL import Image, ImageOps

logo = Image.open("AppDir/usr/share/thenoise-edit/branding/thenoise-edit-logo.png")
ImageOps.pad(logo.convert("RGBA"), (256, 256)).save("thenoise-edit.png")
PY

tag=1-alpha-20251107-1
asset=linuxdeploy-x86_64.AppImage
metadata=$(curl -fsSL --retry 3 "https://api.github.com/repos/linuxdeploy/linuxdeploy/releases/tags/$tag")
digest=$(jq -er --arg name "$asset" '.assets[] | select(.name == $name) | .digest' <<< "$metadata")
[[ "$digest" =~ ^sha256:[0-9a-f]{64}$ ]]
curl -fL --retry 3 "https://github.com/linuxdeploy/linuxdeploy/releases/download/$tag/$asset" -o "$asset"
echo "${digest#sha256:}  $asset" | sha256sum --check
chmod +x "$asset"

export ARCH=x86_64 APPIMAGE_EXTRACT_AND_RUN=1
export LDAI_OUTPUT="thenoise-edit-v$VERSION-linux-$ARCH.AppImage"
export OUTPUT="$LDAI_OUTPUT" LDAI_VERSION="$VERSION"
"./$asset" --appdir AppDir --desktop-file packaging/thenoise-edit.desktop \
    --icon-file thenoise-edit.png --output appimage
test -s "$LDAI_OUTPUT"

# wire_drive normally redirects assets to the checkout, hiding packaging errors.
cat > build/run-appimage <<'SH'
#!/bin/sh
unset NOISE_EDIT_ASSETS
exec "$APPIMAGE_PATH" "$@"
SH
chmod +x build/run-appimage
export APPIMAGE_PATH="$PWD/$LDAI_OUTPUT"
xvfb-run -a /usr/bin/python3 tools/wire_drive.py --bin "$PWD/build/run-appimage" \
    --theme dark --golden tests/golden/view_pan_zoom.png
