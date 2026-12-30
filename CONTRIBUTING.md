# Helping with HS-X1

Bug reports, ideas and photos of your build are welcome in [Issues](https://github.com/Hanish94/hs-x1/issues).

## Reporting a problem

Please include:
- your ESP32 board and display model
- the deck version (**Settings > Software Update**) and PC app version (tray icon > **Settings**)
- your CPU and graphics card, if a reading is wrong
- the last lines of `%APPDATA%\DeskDeck\log.txt`, if the link drops

**Remove private details first:** PC name, network addresses, Wi-Fi name and city.

## Changing the code

1. Fork the repo and make one change at a time.
2. Test it on a real deck, and say which board and display you used.
3. Open a pull request that says what changed and why.

Before you test your own firmware, change `UPDATE_URL` in `DeskDeck/update.h`. Otherwise your deck will offer to replace it with the version from this repo.

**Never commit Wi-Fi names, passwords or keys.**

By sending a change, you agree that it can be used under this project's [MIT licence](LICENSE). Only send code you wrote, or code whose licence allows this, and name its source.
