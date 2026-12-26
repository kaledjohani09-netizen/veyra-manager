# Veyra Manager

A profile manager for jailbroken PS5 consoles: animated avatars, names, saves and trophies for every user, right on your TV.

![A profile's screen](docs/perfil.png)

> [!WARNING]
> **Test version.** It has only been used on one PS5, on firmware **14.23**. It changes the console's saves and profiles:
> back up anything important first, and use it at your own risk. **Do not sign in to PSN** on a jailbroken console.

The app's screens are in Brazilian Portuguese. This page gives the label you will see on screen `like this`.

## What it does

| Feature | |
|---|---|
| **Picture** (`Foto`) | Send it from your phone with a QR code. GIFs and animated PNGs **move** on the home screen; JPG, PNG and WebP stay still. |
| **Name** (`Nome`) | Changes the profile's name on this PS5 (not the PSN ID). Up to 16 letters; accented letters count as 2. |
| **Verified icon** (`Ícone após o nome`) | A badge next to the name on the user switching screen. It is only visual and only shows on this console. |
| **Saves** (`Saves`) | Copies one game or all of them from one profile to another, and undoes the last copy. |
| **Trophies** (`Troféus`) | Shows each game's trophies and unlocks one or all of them. |
| **USB backup** (`Backup no USB`) | Keeps a profile's picture, name, icon and saves, and restores them later. |
| **Back to original** (`Voltar ao original`) | Brings back the picture, name and icon the profile had before. |

| Saves from another profile | A game's trophies |
|---|---|
| ![Saves from other profiles](docs/saves.png) | ![Trophies](docs/trofeus.png) |

The screenshots come from the PC tests, with made-up profiles and games.

## What has been tested

| | On the console (14.23) |
|---|---|
| Installing, opening the app and animated pictures | Works |
| Viewing trophies | Works |
| Verified icon | Only shows on the profile **linked to PSN**. Not on local profiles yet. |
| Copying saves between profiles | Rewritten and **not confirmed yet**: try it first with a game you don't mind losing |
| Unlocking trophies, USB backup, opening screen | Only tested on a PC |
| Other firmwares | Not tested. The tools it uses know firmwares up to 14.42 |

## What you need

- A jailbroken PS5 with an ELF loader on port **9021** and homebrew apps opening normally (kstuff on).
- A phone or computer on the same network, to send the pictures.
- For backups, a USB drive in exFAT or FAT32.

## How to install

1. Download `VeyraManager.elf` from [**Releases**](https://github.com/odevnicolas/veyra-manager/releases).
2. Turn on the PS5, run the jailbreak and stay on the **home screen**, with no games open.
3. Send the file to the PS5's IP address, port **9021**, with the program you already use to send payloads. On Linux or
   macOS, the terminal works too:

   ```sh
   nc PS5_IP 9021 < VeyraManager.elf
   ```

4. Wait for the `Veyra Manager ligado!` notification (Veyra Manager is on) and open the icon under **Media**, on the home
   screen.

**Send the file every time you turn on the PS5.** The icon stays there, but the pictures only move and the app only works
while Veyra is running. If you use an automatic payload loader, add the file to it.

To update, send the new version over the old one.

## How to use it

- **Change the picture:** open the profile, go to `Foto` and choose `Enviar do celular` (send from phone). With the phone on
  the same Wi-Fi, point its camera at the code and choose the image. The limit is 32 MB and, for GIFs, 2048 × 2048.
- **Change the name or icon:** make the change and **close the app**. The home screen restarts to apply it.
- **Copy a save:** go to `Saves`, choose the game and the profile that will receive it. If that profile has no saves on the
  console, open a game on it and save once first.
- **PS4 saves:** they are only copied if the other profile already has a save for the same game.
- **Make a backup:** plug in the USB drive and open `Backup no USB`.

> [!CAUTION]
> **Trophies can't be undone.** The app can't lock them again. If this PS5 goes on PSN later, they go to your account with
> that day's date, and Sony may ban the account or the console.

## The screen went black. Did it freeze?

No. When you change the name or icon, or send a new version over another one, the PS5's home screen has to restart. Veyra
tells you first, the screen goes black for a few seconds and comes back by itself. Don't turn off the console.

## Something went wrong?

| What you see | What to do |
|---|---|
| `O Veyra Manager não está ligado` (Veyra Manager is not running) | Send `VeyraManager.elf` again. |
| `outro app já mudou a tela inicial` (another app already changed the home screen) | Another program uses the same part of the system. Restart the PS5 and send only Veyra. |
| The name or icon didn't change | If a PS5 Themes theme is applied, restart the PS5. |
| `Abra um jogo nele, salve uma vez` (open a game on it, save once) | The receiving profile has no saves yet. Do that and copy again. |
| Colored dots instead of the trophy icons | The PS5 doesn't have that icon where Veyra looks for it. Tell us your firmware in an issue. |

To report a bug, open an [**issue**](https://github.com/odevnicolas/veyra-manager/issues) with:

- your firmware and the jailbreak you use;
- what you did, what you expected and what happened;
- the file `/data/veyra-manager/log.txt`, which you can get over FTP.

The log shows profile numbers, game names and system messages. **Read it before posting it.**

## What it changes on the console

- **`/data/veyra-manager`**: the app, your pictures, the log and a copy of what each profile had before.
- **The icon under Media**: its files in `/user/app/PPSA97243` and `/user/appmeta/PPSA97243`, and the empty folder
  `/system_ex/app/PPSA97243`, where the app is attached until the PS5 restarts.
- **The name and badge**: only on the profile you change.
- **Saves**: only the ones you copy or restore. The save that was there is kept, so you can undo.
- **The animated picture**: nothing on the system's disk. It runs in the home screen's memory and is gone when the PS5
  restarts.

**On your network:** Veyra opens a page on port 8097 to receive the pictures. Anyone on the same network can see the
profiles' names and pictures and send images. Changing profiles, saves and trophies is only possible on the PS5 itself.

Veyra sends nothing to the internet.

### How to remove it

1. In the app, use `Voltar ao original` on each profile you changed, close the app and wait for the home screen to come back.
2. Delete the icon under Media, like any other app.
3. Restart the PS5 and, over FTP, delete the folder `/data/veyra-manager`. Your pictures and the saves kept for undoing go
   with it.

## Building

You need [Docker](https://www.docker.com/) and, on Windows, Git Bash. The first time takes a while, because it downloads the
tools.

```sh
bash build.sh    # out/VeyraManager.elf
bash test.sh     # tests the service on a made-up console
bash shots.sh    # uses the app with a made-up controller and saves the screens to out/shots
```

| Folder | What is in it |
|---|---|
| `src/` | The app you see on the TV (C++) |
| `servico/` | The service that runs it all: profiles, saves, the phone's page and the part that goes into the home screen (C) |
| `assets/` | Logo, icons and the opening picture |
| `tests/`, `host/` | The made-up console and the tests |
| `docker/` | The build tools, with pinned versions |

## Credits

Veyra exists thanks to those who opened the way:

- [ps5-homebrew-ui](https://github.com/BlackBearRevived/ps5-homebrew-ui), by BlackBearReloaded: the app's interface and sounds.
- [LiveShell](https://github.com/ZiZc3/LiveShell), by ZiZc3: how to make the picture move on the home screen.
- [AniketosHEN](https://github.com/xS3Cx/AniketosHEN) and [onionHEN](https://github.com/aydencharles/onionHEN): how to get into the
  home screen, and the trophy functions.
- [PS5 Themes](https://github.com/Blaze414/ps5-theme), by Blaze414, and [ZhiThemes](https://github.com/itsRealZhi/ZhiThemes), by Zhi:
  the base of the app and how to read the console's icons.
- [garlic-savemgr](https://github.com/earthonion/garlic-savemgr), by earthonion, and
  [ps5upload](https://github.com/phantomptr/ps5upload), by phantomptr: how saves work.
- [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk), [elfldr](https://github.com/ps5-payload-dev/elfldr) and
  [offact](https://github.com/ps5-payload-dev/offact), by John Törnblom and ps5-payload-dev.

The libraries and their licenses are in the [third-party notices](TERCEIROS.md).

## License

[GPL-3.0-or-later](LICENSE). No warranty of any kind.

A fan project, not affiliated with Sony. "PlayStation" and "PS5" are trademarks of Sony Interactive Entertainment. No Sony
files come with Veyra: the trophy icons are read from the console itself.
