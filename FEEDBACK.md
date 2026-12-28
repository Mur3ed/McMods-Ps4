# Receiving feedback and error reports in Gmail

The app sends feedback (Settings > Reset & Debug > Support) in this order and stops at the first one that works:
1. The address written in `feedback.json` in this repo (optional, see Option B).
2. FormSubmit (built in).
If neither works, the message is saved on the console and retried the next time the app opens.

## Option A - FormSubmit (nothing to build, but needs one activation)
1. In the app press **Send feedback**, write "test" and send it.
2. Open Gmail (your own gmail account), **also check Spam / Promotions**: FormSubmit sends an e-mail called "Activate your FormSubmit form" / "Confirm your form". Click **Activate**.
3. Send another message from the app. From now on everything arrives in Gmail.
The app shows the service's exact answer, so "FormSubmit is waiting for activation" means step 2 is still pending.

## Option B - your own Google Apps Script (most reliable, sends from your Gmail)
1. Go to https://script.google.com > **New project**.
2. Delete the code and paste the contents of `google-apps-script.gs` from this repo. Save.
3. **Deploy > New deployment > Web app**. Execute as: **Me**. Who has access: **Anyone**. Deploy and accept the Google permission screens (it needs permission to send e-mail).
4. Copy the **Web app URL** (starts with `https://script.google.com/macros/s/.../exec`).
5. Edit `feedback.json` in this repo (main branch):
   ```json
   { "url": "https://script.google.com/macros/s/XXXXXXXX/exec" }
   ```
   Commit. No new PKG is needed: the app reads this file every time it sends a report.

## Privacy
Reports contain only the app version, language/theme, catalog size, error messages and the last ~48 log lines. No names, accounts or personal data. Players can switch automatic reports off in Settings > Reset & Debug.
