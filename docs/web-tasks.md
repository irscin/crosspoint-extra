# Web sync: the To-do list from Google Tasks (X4 and BOOX Picco)

The **Web sync** row of the To-do list (on Home) joins your saved Wi-Fi, sends the tasks you checked on
the device to one Google Tasks list, and replaces the To-do list with that list's open tasks.

Google holds the list. The device only sends check-offs, and a sync replaces the whole To-do list,
so tasks added through Phone sync that are not in Google are dropped.

## How conflicts are settled

Every check-off carries the time you made it on the device (it relies on the device clock, which
Wi-Fi keeps set). For each one the script:

- completes the task, if it was not changed on Google after that time;
- leaves it open, if it was edited, reopened or moved on Google afterwards (the newer change
  wins). The task comes back unchecked and the result screen counts it as "kept open";
- ignores it, if the task was deleted on Google.

A task checked while the device clock was unset counts as checked at the last good sync.

## Setup (once)

### 1. The script, on your Google account

1. Open <https://script.google.com>, then **New project**.
2. Replace the editor's contents with [`scripts/google-tasks-bridge.gs`](../scripts/google-tasks-bridge.gs).
3. Set `KEY` at the top to a long random string, for example the output of `openssl rand -hex 16`.
4. **Services** (left bar) > **+** > **Google Tasks API** > **Add**.
5. **Deploy** > **New deployment** > type **Web app**:
   - Execute as: **Me**
   - Who has access: **Anyone**

   Then **Deploy**, allow access to your tasks, and copy the **Web app URL** (it ends in `/exec`).

"Anyone" means anyone with the URL can reach the script, but without `KEY` it answers only
"Wrong key". Keep the URL and the key private.

When you change the script later, use **Deploy > Manage deployments > Edit > New version**, so the
URL stays the same.

### 2. The device

Create `/.crosspoint/web-tasks.json` on the SD card (or upload it with File transfer):

```json
{
  "url": "https://script.google.com/macros/s/AKfy.../exec",
  "key": "the same KEY as in the script",
  "list": "X4"
}
```

`list` is the title of a Google Tasks list. Leave it out (or empty) to use your default list.

The device must also know your Wi-Fi network: join it once from any Wi-Fi screen.

## Limits

- Open tasks only, at most 40; subtasks follow their parent and start with "- ".
- Titles are cut to 96 bytes and notes to 120.
- Due dates are not shown.
- Tasks cannot be added or edited on the device.
- The app restarts quietly when you leave the sync screen (like the other Wi-Fi screens) and
  shows Home again.

## Troubleshooting

| Message | Meaning |
| --- | --- |
| Put web-tasks.json in /.crosspoint/ | The file is missing, not valid JSON, has no key, or the URL is not https. |
| Could not reach the sync script | No connection to Google, or the device ran low on memory. |
| Unexpected reply: check the script deployment | Google sent a page, not JSON: usually access is not set to **Anyone**, or the URL is not the `/exec` one. |
| The sync script reported an error | The script's own message is shown underneath, for example "Wrong key" or "No list named ...". |
