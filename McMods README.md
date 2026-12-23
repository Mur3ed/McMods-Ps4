# McMods for PS4

**McMods** (`MCMD00022` • Version `22.0`) is a modern, English-first Minecraft Bedrock mod and add-on browser built natively for jailbroken PlayStation 4 consoles. Browse, search, download, and install over **4,300+ Bedrock add-ons, texture packs, shaders, and worlds** directly from your PS4 with a smooth, vibrant glassmorphic interface.

---

## ✨ Features

* **Massive Online Catalog:** Access **4,324+ Minecraft Bedrock mods**, add-ons, texture packs, shaders, and worlds synced directly from GitHub (`Y4ll/Store-Mods-Ps4`).
* **Modern Glassmorphic UI:** Features smooth anti-aliased fonts (*Plus Jakarta Sans*, *Inter*, and *JetBrains Mono*), translucent glass cards, a live preview panel, and smooth scrolling.
* **Custom Themes & Looping Video Backgrounds:**
  * **4 Static Themes:** Aqua (default), Esmeralda, Amatista, and Oro Negro.
  * **4 Animated Video Themes:** Overworld, Nether, Aether, and End (pre-rendered looping sequences inside the package).
* **Built-In Installation Manager:** Easily view downloaded packs, check storage usage, and install add-ons directly into Minecraft.
* **Fast Caching & Mirror Fallback:** Saves the catalog and thumbnails locally on the console for faster loading, uses persistent connections, and automatically falls back to `jsDelivr` if `raw.githubusercontent.com` is unreachable.
* **QWERTY Search Keyboard:** Quickly search mods by title or creator name using the redesigned on-screen keyboard.
* **Redesigned Settings Menu:** Categorized settings for General, Interface & Theme, Downloads & Cache, Minecraft Integration, Network & Sources, and Reset & Debug.
* **Refined Audio:** Soft, low-volume sine-wave sound effects with no harsh clicks.

---

## 🎮 Controls

### Home Page
| Button | Action |
| :--- | :--- |
| **L1 / R1** | Switch category tabs (*All, Add-ons, Textures, Other, Popular, New, Favorites, Downloaded*) |
| **X** | Open the selected mod's detail page |
| **R2** | Quick-download mod directly from the home page |
| **L2** | Add or remove mod from Favorites |
| **Triangle (△)** | Open Search (QWERTY keyboard) |
| **Square (□)** | Reload the catalog |
| **Options** | Open Settings |
| **Circle (○)** | Go back (**Double-tap Circle** on Home Page to close the app) |
| **R3** | Open Sort & Minecraft-version Filters |
| **L3** | Open the Installation Manager |

### Mod Detail Page
* **X:** Download / Install
* **R2:** Open the Installation Manager
* **Options:** Search all mods by the same creator
* **Circle (○):** Return to catalog

### Search Keyboard
* **Square (□):** Delete character
* **Triangle (△):** Insert space
* **Options:** Execute search

---

## 📦 Mods & Content Available

McMods currently pulls **4,324+ items** from the online catalog, including:
* **Add-ons & Mods:** Gameplay overhauls, lucky blocks, tools, mobs, and Bedrock essentials.
* **Texture Packs & Shaders:** Visual upgrades, night vision, X-ray outlines, glowing ores, and deferred/vibrant shaders.
* **Worlds & Other:** Survival maps, skyblocks, and utility packs.

> **Note:** All mods are loaded dynamically from `catalog.json`. No manual updates to the `.pkg` are needed when new mods are added to the catalog.

---

## 🛠️ How to Install

### Requirements
* A **jailbroken PlayStation 4** (GoldHEN / HEN enabled).
* Minecraft: Bedrock Edition installed on your PS4.
* A USB drive formatted to **exFAT** or **FAT32**.

### Installation Steps
1. Download the latest `McMods.pkg` from the **[Releases](../../releases)** page of this repository.
2. Copy `McMods.pkg` to the root of your USB drive.
3. Plug the USB drive into your PS4.
4. Go to **Settings → GoldHEN → Package Installer** (or Debug Settings → Game → Package Installer).
5. Select **`McMods.pkg`** and install it.

---

## 🚀 How to Use (Important Steps)

To properly inject mods into Minecraft, follow these steps in order:

1. **Open Minecraft first** so the game initializes its temporary files.
2. **Open McMods** from the PS4 home screen.
3. **Choose and download** the mods you want (press **X** to view details or **R2** to quick-download from the home page).
4. **Install the mods** via the **Installation Manager** (press **L3** on the home page or go to **Settings → Downloads & Cache**).
5. **Close and reopen Minecraft** so the mods are properly injected into Minecraft's temporary files and show up in-game.

> **⚠️ Important Note about Restarting Your PS4:** Because mods are injected into Minecraft's **temporary files**, turning your PS4 off and back on may cause those mods to be lost. If that happens, you do **not** need to re-download them—just open Minecraft, open McMods, go to the Installation Manager, and **inject (install) them again**.

### Extra Tips
* **Changing Themes:** Press **Options** to open Settings → **Interface & Theme** → **Background Theme** to switch between static themes and the 4 animated video themes (*Overworld, Nether, Aether, End*).
* **Clearing Cache:** If images or the catalog seem outdated, go to **Settings → Downloads & Cache → Clear image & catalog cache**.

---

## ⚠️ Troubleshooting

* **Slow initial catalog load:** The first launch downloads the catalog and thumbnails. Subsequent launches will be faster thanks to local caching.
* **Offline mode:** If there is no internet connection, McMods will automatically load your last saved catalog in offline mode.
* **Red error banner on video themes:** If a video theme fails to load a frame file, a red banner will display the file name and error code. You can switch back to a static theme (like *Aqua*) under Settings → Interface & Theme.

---

## ℹ️ App Info
* **App Name:** McMods
* **Title ID:** `MCMD00022`
* **Current Version:** `22.0`
* **Platform:** PlayStation 4 (Homebrew `.pkg`)
* **Default Language:** English (Spanish also available in Settings → General)

---

*Disclaimer: This is an unofficial homebrew utility for jailbroken PS4 consoles. Use at your own risk. All mods and add-ons belong to their respective creators.*