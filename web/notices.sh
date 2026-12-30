#!/bin/bash
# Makes site/licences.txt: the licence texts of everything built into the firmware, taken from the versions really used.
# A missing text gives a warning on the build page. It never stops the firmware from being published.
set -uo pipefail
OUT=site/licences.txt
CORE=$(find "$HOME/.arduino15/packages/esp32/hardware/esp32" -mindepth 1 -maxdepth 1 -type d 2>/dev/null | head -n 1)
LIB="$HOME/Arduino/libraries"

title() { printf '\n\n%s\n%s\n%s\n\n' "$(printf '=%.0s' {1..78})" "$1" "$(printf '=%.0s' {1..78})" >> "$OUT"; }
add() {                                       # add "title" "link" file-or-empty [fallback address]
  title "$1"
  echo "Source: $2" >> "$OUT"; echo >> "$OUT"
  if [ -n "$3" ] && [ -s "$3" ]; then cat "$3" >> "$OUT"
  elif [ -n "${4:-}" ] && curl -fsSL --retry 3 --max-time 60 "$4" -o /tmp/notice.txt && [ -s /tmp/notice.txt ]; then cat /tmp/notice.txt >> "$OUT"
  else echo "The licence text could not be copied. Read it at the link above." >> "$OUT"; echo "::warning::No licence text found for: $1"; fi
}

cat > "$OUT" <<TXT
HS-X1 firmware: licences

The HS-X1 code is under the MIT licence. The firmware file also contains the projects below, under their own licences.
The complete source code and the build steps are at https://github.com/${GITHUB_REPOSITORY:-Hanish94/hs-x1}
so you can change any of these parts and build the firmware again.
TXT
add "HS-X1 (MIT)" "https://github.com/${GITHUB_REPOSITORY:-Hanish94/hs-x1}" LICENSE
add "Arduino core for ESP32 (LGPL-2.1)" "https://github.com/espressif/arduino-esp32" "$CORE/LICENSE.md" "https://raw.githubusercontent.com/espressif/arduino-esp32/master/LICENSE.md"
add "ESP-IDF and Mbed TLS (Apache-2.0). Its other parts are listed at https://docs.espressif.com/projects/esp-idf/en/stable/esp32/COPYRIGHT.html" "https://github.com/espressif/esp-idf" "" "https://raw.githubusercontent.com/espressif/esp-idf/master/LICENSE"
add "LovyanGFX (FreeBSD licence)" "https://github.com/lovyan03/LovyanGFX" "$LIB/LovyanGFX/license.txt" "https://raw.githubusercontent.com/lovyan03/LovyanGFX/master/license.txt"
add "ArduinoJson (MIT)" "https://github.com/bblanchon/ArduinoJson" "$LIB/ArduinoJson/LICENSE.txt" "https://raw.githubusercontent.com/bblanchon/ArduinoJson/7.x/LICENSE.txt"
sed -n '1,/\*\//p' "$LIB/XPT2046_Touchscreen/XPT2046_Touchscreen.h" 2>/dev/null > /tmp/xpt.txt || true
grep -qi permission /tmp/xpt.txt || : > /tmp/xpt.txt
add "XPT2046_Touchscreen (notice from its source file)" "https://github.com/PaulStoffregen/XPT2046_Touchscreen" /tmp/xpt.txt
add "DejaVu Fonts" "https://dejavu-fonts.github.io/" licenses/DejaVu.txt
echo "Licences: $(wc -l < "$OUT") lines"
exit 0
