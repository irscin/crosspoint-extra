/**
 * CrossPoint X4 "Web sync" bridge for Google Tasks (see docs/web-tasks.md).
 *
 * Deploy as a web app under your own Google account (Execute as: Me, Who has access: Anyone).
 * The device never sees your Google login: it calls this script's /exec URL with KEY.
 *
 *   GET ?key=KEY&list=<list title>&done=<taskId>.<unixSeconds>,...
 *
 * For each check-off: the task is completed, unless it was changed on Google after the device
 * checked it (the newer change wins), or it no longer exists. Then the list's open tasks are
 * returned, subtasks right after their parent.
 *
 * Needs the "Google Tasks API" advanced service (Editor > Services > + > Tasks API).
 */

// Change this to a long random string and put the same value in web-tasks.json on the device.
const KEY = 'change-me';
// List used when the device sends no list title.
const DEFAULT_LIST = '@default';
// The device keeps at most this many tasks.
const MAX_ITEMS = 40;

function doGet(e) {
  try {
    return reply(sync(e.parameter || {}));
  } catch (err) {
    return reply({ok: false, error: String(err && err.message ? err.message : err).slice(0, 80)});
  }
}

function reply(obj) {
  return ContentService.createTextOutput(JSON.stringify(obj)).setMimeType(ContentService.MimeType.JSON);
}

function sync(p) {
  if (!p.key || p.key !== KEY) return {ok: false, error: 'Wrong key'};
  const listId = findList(p.list);
  if (!listId) return {ok: false, error: 'No list named "' + p.list + '"'};

  let applied = 0;
  let skipped = 0;
  for (const entry of (p.done || '').split(',')) {
    const dot = entry.lastIndexOf('.');
    if (dot <= 0) continue;
    const id = entry.slice(0, dot);
    const checkedAt = Number(entry.slice(dot + 1)) * 1000;
    let task;
    try {
      task = Tasks.Tasks.get(listId, id);
    } catch (err) {
      skipped++;  // deleted on Google
      continue;
    }
    if (task.deleted) {
      skipped++;
      continue;
    }
    if (task.status === 'completed') {
      applied++;  // already done (or a repeat of an earlier sync): nothing to change
      continue;
    }
    // Edited on Google after the device's check-off (or the check time is unknown): Google wins.
    if (!checkedAt || new Date(task.updated).getTime() > checkedAt) {
      skipped++;
      continue;
    }
    Tasks.Tasks.patch({status: 'completed'}, listId, id);
    applied++;
  }

  return {
    ok: true,
    now: Math.floor(Date.now() / 1000),
    applied: applied,
    skipped: skipped,
    items: openTasks(listId),
  };
}

function findList(title) {
  if (!title) return DEFAULT_LIST;
  let pageToken;
  do {
    const page = Tasks.Tasklists.list({maxResults: 100, pageToken: pageToken});
    for (const list of page.items || []) {
      if (list.title === title) return list.id;
    }
    pageToken = page.nextPageToken;
  } while (pageToken);
  return null;
}

function openTasks(listId) {
  let all = [];
  let pageToken;
  do {
    const page = Tasks.Tasks.list(listId, {
      showCompleted: false, showHidden: false, showDeleted: false, maxResults: 100, pageToken: pageToken,
    });
    all = all.concat(page.items || []);
    pageToken = page.nextPageToken;
  } while (pageToken);

  const byPosition = (a, b) => (a.position < b.position ? -1 : a.position > b.position ? 1 : 0);
  const top = all.filter(t => !t.parent).sort(byPosition);
  const ordered = [];
  for (const parent of top) {
    ordered.push(parent);
    all.filter(t => t.parent === parent.id).sort(byPosition).forEach(child => ordered.push(child));
  }
  return ordered
    .filter(t => (t.title || '').trim() !== '')
    .slice(0, MAX_ITEMS)
    .map(t => ({
      id: t.id,
      title: (t.parent ? '- ' : '') + t.title.slice(0, 96),
      notes: (t.notes || '').slice(0, 120),
    }));
}
