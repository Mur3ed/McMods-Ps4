# Publishing McMods updates from your GitHub repo

The app checks this file on GitHub (at launch and from Settings > Reset & Debug > Check for McMods update):

    https://raw.githubusercontent.com/Mur3ed/McMods-Ps4/main/app_update.json

## Steps for every new version
1. Build the new PKG (the version number is baked into the PKG, for example 23.1).
2. On GitHub open your repo > **Releases** > **Draft a new release**.
   - Tag: `v23.1`  (any name works)
   - Attach the file **McMods.pkg** as a release asset.
   - Publish the release.
   (Do not commit the PKG into the repo itself: it is about 135 MB and GitHub rejects files over 100 MB. Releases allow up to 2 GB.)
3. Edit **app_update.json** in the root of the repo (`main` branch) so it points to that asset:

```json
[
  {
    "name": "23.1",
    "summary": "What is new in this version",
    "url": "https://github.com/Mur3ed/McMods-Ps4/releases/download/v23.1/McMods.pkg",
    "size": 135593984
  }
]
```
   - `name` must be the same version number you built (it is compared with the installed version).
   - `size` is the PKG size in bytes (optional, only used for the progress bar).
4. Commit. Players will see "Update available: 23.1" in the header, can open Settings > Reset & Debug > Check for McMods update, and the app downloads the PKG to `/data/pkg/McMods-23.1.pkg`.
5. They install it from the PS4: Settings > Debug Settings > Package Installer (the same way as the first install).

## Notes
- The add-on list (catalog) still comes from Y4LL's repo; only the app update comes from yours.
- If github.com is unreachable the app retries and falls back to a jsDelivr mirror for small files.
