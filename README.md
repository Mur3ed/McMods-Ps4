# McMods for PS4

A fast, good-looking store for **Minecraft Bedrock add-ons** on a jailbroken PS4. Browse thousands of add-ons, download
them and install them into Minecraft without a PC.

- Title ID: `MCMD00022`  ·  also on PKG-Zone: https://pkg-zone.com/details/MCMD00022
- Languages: English, Español, العربية
- Animated video themes: Overworld, Nether, Aether and End

## How to install mods in Minecraft
1. Open **Minecraft** first so the game initializes its temporary files.
2. Open **McMods** from the PS4 home screen.
3. Choose and download the mods you want (press **X** to view details or **R2** to quick-download from the home page).
4. Install them with the **Installation Manager** (press **L3** on the home page or go to Settings > Downloads & Cache).
5. Close and reopen Minecraft so the mods are properly injected into Minecraft's temporary files and show up in-game.

> **Note about restarting your PS4:** mods are injected into Minecraft's temporary files, so turning the PS4 off and on
> may remove them. You do not need to download them again: open Minecraft, open McMods, go to the Installation Manager
> and install them again.

## Controls (home page)
| Button | Action |
|---|---|
| Arrows | Move between cards |
| **X** | Open the mod page |
| **R2** | Download the selected mod without opening its page |
| **L2** | Add / remove favorite |
| **L1 / R1** | Change category |
| **Triangle** | Search (QWERTY keyboard) |
| **Square** | Reload the catalog |
| **Options** | Settings |
| **Circle** | Back (press twice on the home page to exit) |
| **R3** | Filters (sort order, Minecraft version) |
| **L3** | Installation Manager |
| Touchpad | Help |

## Feedback
Settings > Reset & Debug > **Send feedback** opens an on-screen keyboard and e-mails your message (with the app version and recent log) to the developer. The app can also send error reports automatically (it can be turned off in the same section; no personal data is sent).

## Updating the app
Updates are published from this repo – see [UPDATING.md](UPDATING.md). The app checks `app_update.json` at launch and in
Settings > Reset & Debug > Check for McMods update.

## Building
```
./build.sh        # Ubuntu 22.04 / 24.04 or WSL. Produces McMods.pkg
```
Change `VERSION` before every release. The add-on list is loaded from Y4LL's catalog
(`CATALOG_URL` in `build.sh`); point it to your own `catalog.json` if you want to host a catalog.

## Repository layout
```
app/            PS4 app: C++ source (app/src), Makefile, icon, video themes (app/Media)
tools/          generators for fonts/logo/videos and the PC preview harness (platform_pc.cpp)
server/         optional PC server for the "PC mode" (LAN)
ejemplo_repo/   example catalog layout
app_update.json what the in-app updater reads
VERSION         version number used by build.sh
```

## Catalog
McMods reads its add-on list from **https://github.com/Mur3ed/McMods-Catalog** and automatically falls back to the original
McStore catalog if that repo is not available. See that repo's README to grow the catalog with your own CurseForge key.

## License and credit
McMods is a **modified version of McStore by Y4LL** (https://github.com/Y4ll/Store-Mods-Ps4). The code is MIT licensed and
the original content CC BY 4.0: see [LICENSE](LICENSE), [NOTICE](NOTICE) and [LICENSE-CONTENT.md](LICENSE-CONTENT.md),
which must be kept when you copy or republish this project.

## Thanks
Huge thanks to **Y4LL**, who made the original McStore and the add-on catalog. See [THIRD_PARTY.md](THIRD_PARTY.md).
