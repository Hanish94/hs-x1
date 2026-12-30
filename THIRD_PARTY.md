# Third-party software and services

The [MIT licence](LICENSE) covers the HS-X1 code. The projects below keep their own licences.

The full licence texts come with every release:
- **Firmware:** [licences.txt](https://hanish94.github.io/hs-x1/licences.txt), linked from the install page
- **PC app:** `DeskDeck_licences.txt`, next to `DeskDeck.exe` on the [Releases page](https://github.com/Hanish94/hs-x1/releases)

## In the firmware

| Project | Used for | Licence |
|---|---|---|
| [Arduino core for ESP32](https://github.com/espressif/arduino-esp32) | Base system | LGPL-2.1 |
| [ESP-IDF](https://github.com/espressif/esp-idf) | Wi-Fi, updates, secure connections | Apache-2.0, with [parts under other licences](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/COPYRIGHT.html) |
| [LovyanGFX](https://github.com/lovyan03/LovyanGFX) | Display | FreeBSD, with [parts under MIT, BSD and others](https://github.com/lovyan03/LovyanGFX#license) |
| [ArduinoJson](https://github.com/bblanchon/ArduinoJson) | Data format | MIT |
| [XPT2046_Touchscreen](https://github.com/PaulStoffregen/XPT2046_Touchscreen) | Touch | Notice inside its source file |
| [DejaVu Fonts](https://dejavu-fonts.github.io/) | Text on the deck, converted to `fonts.h` | [Bitstream Vera / DejaVu](licenses/DejaVu.txt) |

## In DeskDeck.exe

| Project | Used for | Licence |
|---|---|---|
| [LibreHardwareMonitor](https://github.com/LibreHardwareMonitor/LibreHardwareMonitor) | Sensors, unmodified | MPL-2.0 |
| [HardwareMonitor](https://github.com/snip3rnick/PyHardwareMonitor) | Connects Python to the sensors | BSD-3-Clause |
| [pystray](https://github.com/moses-palmer/pystray) | Tray icon, unmodified | LGPL-3.0 |
| [psutil](https://github.com/giampaolo/psutil) | RAM, apps and drives | BSD-3-Clause |
| [pySerial](https://github.com/pyserial/pyserial) | USB link | BSD |
| [Pillow](https://github.com/python-pillow/Pillow) | Tray picture | MIT-CMU |
| [Python.NET](https://github.com/pythonnet/pythonnet) | Runs the sensor library | MIT |
| [Python](https://www.python.org/) | Runs the app | PSF |
| [PyInstaller](https://pyinstaller.org/) | Makes the EXE | GPL-2.0, with an exception for the EXE files it makes |

You can replace the LGPL parts with your own versions: all the code and build steps are in this repo.

## Not included, used when you agree or connect

| Project or service | Used for | Terms |
|---|---|---|
| [PawnIO](https://github.com/namazso/PawnIO) | Sensor driver. The app downloads the official installer after asking | GPL-2.0 or later |
| [ESP Web Tools](https://github.com/esphome/esp-web-tools) | Browser installer | Apache-2.0 |
| [Open-Meteo](https://open-meteo.com/) | Weather data by Open-Meteo.com | [CC BY 4.0](https://open-meteo.com/en/licence) for the data. The free service is for non-commercial use |
| [ip-api.com](https://ip-api.com/) | Guesses your city once | [Non-commercial use only](https://ip-api.com/docs/legal) |

## If you share your own version

1. Keep `LICENSE`, `THIRD_PARTY.md` and the `licenses` folder.
2. Keep the **Open-Meteo.com** credit on the Weather page.
3. If you share an EXE, share `DeskDeck_licences.txt` with it.
4. Do not share an EXE made with `Build_DeskDeck_EXE.bat`. It can contain driver files from your PC. For a file to share, run `python build_exe.py --public`.
5. If you sell it, use paid or other weather and city services.

*This is a good-faith summary, not legal advice. The licence texts decide.*
