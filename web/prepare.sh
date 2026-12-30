#!/bin/bash
# Collects the built files into the folder "site", which becomes the public update page.
set -euo pipefail
VERSION=$(tr -d ' \r\n' < version.txt)
[[ "$VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "version.txt must look like 1.0.0"; exit 1; }
mkdir -p site
cp out/DeskDeck.ino.bin            site/firmware.bin
cp out/DeskDeck.ino.bootloader.bin site/bootloader.bin
cp out/DeskDeck.ino.partitions.bin site/partitions.bin
BOOT=$(find "$HOME/.arduino15/packages/esp32" -name boot_app0.bin | head -n 1)
[ -n "$BOOT" ] || { echo "boot_app0.bin was not found"; exit 1; }
cp "$BOOT" site/boot_app0.bin
SIZE=$(stat -c %s site/firmware.bin)
[ "$SIZE" -le 1966080 ] || { echo "The firmware is too big for Wi-Fi updates: $SIZE bytes"; exit 1; }
SHA=$(sha256sum site/firmware.bin | cut -d ' ' -f 1)
sed "s/@VERSION@/$VERSION/g" web/index.html > site/index.html
# read by the deck when it checks for updates
printf '{"version":"%s","file":"firmware.bin","size":%s,"sha256":"%s"}\n' "$VERSION" "$SIZE" "$SHA" > site/update.json
# read by the browser installer
cat > site/manifest.json <<JSON
{
  "name": "HS-X1",
  "version": "$VERSION",
  "new_install_prompt_erase": true,
  "new_install_improv_wait_time": 0,
  "builds": [
    { "chipFamily": "ESP32", "parts": [
      { "path": "bootloader.bin", "offset": 4096 },
      { "path": "partitions.bin", "offset": 32768 },
      { "path": "boot_app0.bin", "offset": 57344 },
      { "path": "firmware.bin", "offset": 65536 }
    ] }
  ]
}
JSON
echo "HS-X1 $VERSION is ready: $SIZE bytes"
