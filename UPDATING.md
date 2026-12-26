# Publishing McMods updates from your GitHub repo

The app looks for updates in this order, so it never shows a raw "404" error:
1. `app_update.json` in the root of the `main` branch of this repo (optional).
2. If that file is missing, the **latest GitHub Release** of this repo (version = the tag, for example `v24.1`, and the first `.pkg` asset).
3. If the release link in the JSON fails, it downloads `releases/latest/download/McMods.pkg`.
If nothing is published yet the app just says it is up to date.

## Easiest way (only a Release)
1. Build the PKG (`./build.sh`, version in the `VERSION` file, for example `24.1`).
2. GitHub > **Releases** > **Draft a new release**. Tag `v24.1`, attach the file **McMods.pkg** (keep that exact name), publish.
That is all: players see "Update available: 24.1" and can download it from Settings > Reset & Debug > Check for McMods update.

## Optional: app_update.json (shows your own text)
```json
[
  { "name": "24.1", "summary": "What is new", "url": "https://github.com/Mur3ed/McMods-Ps4/releases/download/v24.1/McMods.pkg", "size": 135659520 }
]
```
`name` must match the version you built. Do not commit the PKG itself into the repo (it is bigger than GitHub's 100 MB file limit); use Releases.

## After downloading
The PKG is saved on the PS4 as `/data/pkg/McMods-<version>.pkg`. Install it from Settings > Debug Settings > Package Installer.

## Feedback and error reports
Feedback and automatic error reports go to the e-mail in `FEEDBACK_URL` (`app/src/main.cpp`, currently zinoughz22@gmail.com)
through the free FormSubmit service. **First time only:** FormSubmit sends an activation e-mail to that address; click the link in it
(check spam). Until you do, reports are not delivered. FormSubmit can then give you a private alias URL
(`https://formsubmit.co/el/xxxxxxxx`) that hides the e-mail address: put it in `FEEDBACK_URL` in `app/src/main.cpp`
and rebuild if you do not want your address inside the app.
