# HS-X1 (Desk Deck)

**Live PC stats, a desk clock and weather on a 2.8" ESP32 touch display. It installs from your browser and updates itself over Wi-Fi.**

<p align="center"><img src="docs/demo.gif" width="300" alt="HS-X1 start-up screen, Home with the PC off and on, live sensors and Desk Mode"></p>

### [Install the firmware](https://hanish94.github.io/hs-x1/) · [Download the PC app](https://github.com/Hanish94/hs-x1/releases/latest/download/DeskDeck.exe) · [Wiring](#wiring)

> [!IMPORTANT]
> This is for a **separate ESP32 board and a 2.8" ILI9341 display**, wired as shown below. The all-in-one **Cheap Yellow Display (ESP32-2432S028R) is not supported yet**, because its pins are different. [Want to help test it?](#help-wanted)

## What it does

- **Sensors:** CPU, GPU and RAM on one page, with circular meters and a pulse line that follows real power draw
- **Detail pages:** cores, five-minute graphs, peaks, VRAM, top apps and drives
- **PC power estimate and FPS** at a glance
- **Desk Mode:** clock, calendar, live weather and forecast when the PC is off
- **Auto switch:** shows sensors when the PC is on and the clock when it is off
- **Wi-Fi setup by QR code:** no names or passwords in the code
- **USB or Wi-Fi** link to the PC
- **Updates over Wi-Fi:** each one is checked before it is used, and nothing installs until you tap
- **Night mode** and three themes

![Sensors, CPU, RAM, Desk Mode and Weather pages](docs/screens.png)

![Classic, Neon and Stealth themes](docs/themes.png)

*These pictures come from the real drawing code with sample readings.*

## What you need

| Part | Notes |
|---|---|
| ESP32 dev board | The original ESP32 with 4 MB flash (ESP32-WROOM-32). Not the S2, S3 or C3 |
| 2.8" SPI display | ILI9341, 240x320, with XPT2046 resistive touch and a 14-pin header |
| 14 jumper wires | Three ESP32 pins are shared, so you need a breadboard or joined wires |
| USB data cable | Charge-only cables will not work |
| Windows 10 or 11 PC, 64-bit | Only for the PC stats. The clock and weather work without a PC |

## Wiring

![Wiring diagram](docs/wiring.png)

| Display | ESP32 | | Touch | ESP32 |
|---|---|---|---|---|
| VCC | 3V3 or 5V * | | T_CLK | 18 (shared) |
| GND | GND | | T_DIN | 23 (shared) |
| CS | 15 | | T_DO | 19 (shared) |
| RESET | 4 | | T_CS | 27 |
| DC / RS | 2 | | T_IRQ | 33 |
| SDI (MOSI) | 23 | | | |
| SCK | 18 | | | |
| SDO (MISO) | 19 | | | |
| LED | 32 ** | | | |

\* Check what your module accepts. If its J1 jumper is soldered, use 3V3 only.
\** GPIO 32 dims the backlight. This suits modules with a backlight transistor on board. If yours has none, add one, because an ESP32 pin cannot safely power a backlight by itself.

Wired differently? Change the numbers under `YOUR WIRING` in [`DeskDeck.ino`](DeskDeck/DeskDeck.ino) and build it yourself. Before you do, read [Make your own version](#make-your-own-version).

## Set it up

**1. Install the firmware**
1. Plug the ESP32 into a computer.
2. Open the **[install page](https://hanish94.github.io/hs-x1/)** in Chrome or Edge.
3. Click **Install** and choose the COM port. If it cannot connect, hold the **BOOT** button.

**2. Connect it to Wi-Fi**
1. Scan the QR code on the deck with your phone and join its network.
2. Pick your home Wi-Fi (2.4 GHz only) and type the password. If the page does not open, go to `http://192.168.4.1`.
3. Confirm your city for the weather.

**3. Add your PC**
1. Download **[DeskDeck.exe](https://github.com/Hanish94/hs-x1/releases/latest/download/DeskDeck.exe)** and run it. It needs administrator rights to read the sensors.
2. The first time, it asks to install [PawnIO](https://pawnio.eu/), the driver needed for CPU temperature, power and fan speed. You can say no and still get the other readings.
3. Connect by USB, or type the 4-digit code from the deck to use Wi-Fi.

The app stays in the system tray, near the clock.

**About the Windows warning:** the EXE is not signed, so SmartScreen may warn you. GitHub builds it from the code in this repo, and each release lists its SHA-256. You can also [read the code](DeskDeck_PC/desk_deck.py) or build it yourself with `Build_DeskDeck_EXE.bat`.

## Updates

The deck checks once a day. A green dot on **Settings** means an update is ready. Open **Settings > Software Update** and tap **UPDATE NOW**. If the new version does not start properly, the deck is designed to go back to the old one.

## If something is wrong

| What you see | What to do |
|---|---|
| White or blank screen | Check CS, DC, RESET and power |
| Taps land in the wrong place | Hold the **SETTINGS** title for 3 seconds, then tap **Calibrate touch** |
| Install page shows no COM port | Try another cable, then install the driver for your board's USB chip (often CP210x or CH340) |
| App says the USB port is in use | Close Arduino Serial Monitor or any other serial program |
| Deck is not found by Wi-Fi | Put the PC and deck on the same network. Guest networks often block this |
| The PC dot is amber | The latest reading is late, so the deck shows the last values. It clears by itself |
| A reading is missing or wrong | Right-click the tray icon and choose **Sensor report** |
| FPS stays at `--` | It appears only if your graphics driver reports it. Many do not |

Still stuck? [Open an issue](https://github.com/Hanish94/hs-x1/issues) with your display model, graphics card and a photo. The sensor report shows your PC name, top apps and drives, so remove anything private first. See [how to report a problem](CONTRIBUTING.md).

## Good to know

- **PC power is an estimate:** (CPU + GPU + about 50 W) ÷ 0.88. Use a wall meter for real numbers.
- **Privacy:** there is no account and no tracking. The deck contacts Open-Meteo for weather, ip-api.com to guess your city, public time servers, and this GitHub page for updates.
- **Security:** on Wi-Fi, readings travel unencrypted between the PC and deck, and your Wi-Fi password is stored unencrypted on the ESP32. Use a network you trust, and run **Factory reset** before giving the deck away.
- **Weather data by [Open-Meteo.com](https://open-meteo.com/)** (CC BY 4.0). The weather and city services are free for non-commercial use.

## Make your own version

Fork the repo, then set **Settings > Pages > Source** to **GitHub Actions**. Every push builds the firmware and publishes your own install page.

**Change `UPDATE_URL` in [`update.h`](DeskDeck/update.h) to your own page.** Otherwise your deck will take its updates from this repo and lose your changes.

| Folder | What is inside |
|---|---|
| `DeskDeck` | ESP32 firmware (Arduino, LovyanGFX) |
| `DeskDeck_PC` | Windows app (Python) |
| `web` | Install page and update files |

## Help wanted

- **Cheap Yellow Display owners:** a version for the ESP32-2432S028R is the next idea. [Open an issue](https://github.com/Hanish94/hs-x1/issues) if you can test it.
- Bug reports, photos of your build and ideas are welcome.

## Support this project

HS-X1 is free and always will be. If it helped you, you can buy me a chai ☕

| UPI (India) | PayPal |
|:---:|:---:|
| <img src="docs/upi-qr.png" width="220" alt="UPI QR code"> | <img src="docs/paypal-qr.png" width="220" alt="PayPal QR code"> |
| Scan with any UPI app | Scan with your phone camera |

A ⭐ on this repo helps too!

## Licence and credits

Designed and built by **Hanish Singh**.

| You can | You need to |
|---|---|
| Use, change and share the HS-X1 code, also in paid work | Keep the copyright and licence text ([MIT](LICENSE)) |
| Share the firmware or `DeskDeck.exe` | Include the licences of the parts inside |
| Sell your own version | Also use other weather and city services, because the free ones are for non-commercial use |

HS-X1 relies on LovyanGFX, XPT2046_Touchscreen, ArduinoJson, LibreHardwareMonitor, pystray and others. [THIRD_PARTY.md](THIRD_PARTY.md) lists each one with its licence.

There is no warranty. You build and use it at your own risk.

[What changed](CHANGELOG.md) · [Help with the project](CONTRIBUTING.md) · [Security](SECURITY.md)
