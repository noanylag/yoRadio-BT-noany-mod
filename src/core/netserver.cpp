#include "options.h"
#include "Arduino.h"
#include <SPIFFS.h>
#include <Update.h>
#include "config.h"
#include "netserver.h"
#include "player.h"
#include "telnet.h"
#include "display.h"
#include "network.h"
#include "mqtt.h"
#include "controls.h"
#include "commandhandler.h"
#include "timekeeper.h"
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
#include "../bt/bt_bridge.h"
#endif
#include "../displays/dspcore.h"
#include "../displays/widgets/widgetsconfig.h" //BitrateFormat


#if DSP_MODEL==DSP_DUMMY
#define DUMMYDISPLAY
#endif

#if defined(USE_SD) || defined(USE_USB_HOST)
#include "sdmanager.h"
#endif
#ifndef MIN_MALLOC
#define MIN_MALLOC 24112
#endif
#ifndef NSQ_SEND_DELAY
  #define NSQ_SEND_DELAY       pdMS_TO_TICKS(300)
#endif
#ifndef NS_QUEUE_TICKS
  #define NS_QUEUE_TICKS 0
#endif

#ifdef DEBUG_V
#define DBGVB( ... ) { char buf[200]; sprintf( buf, __VA_ARGS__ ) ; Serial.print("[DEBUG]\t"); Serial.println(buf); }
#else
#define DBGVB( ... )
#endif

extern void updateFaderState();

//#define CORS_DEBUG

NetServer netserver;

AsyncWebServer webserver(80);
AsyncWebSocket websocket("/ws");

void handleUpload(AsyncWebServerRequest *request, String filename, size_t index, uint8_t *data, size_t len, bool final);
void handleIndex(AsyncWebServerRequest * request);
void handleNotFound(AsyncWebServerRequest * request);
void onWsEvent(AsyncWebSocket *server, AsyncWebSocketClient *client, AwsEventType type, void *arg, uint8_t *data, size_t len);

bool  shouldReboot  = false;
#ifdef MQTT_ROOT_TOPIC
bool  mqttplaylistblock = false;
void mqttplaylistSend() {
  mqttplaylistblock = true;
  mqttPublishPlaylist();
  mqttplaylistblock = false;
}
#endif

char* updateError() {
  sprintf(netserver.nsBuf, "Update failed with error (%d)<br /> %s", (int)Update.getError(), Update.errorString());
  return netserver.nsBuf;
}
#if defined(USE_SD) || defined(USE_USB_HOST)

static bool ensureStorageMounted() {
  if (netserver.sdReindexRunning) {
    return false;
  }
  if (!sdman.ready) {
    sdman.start(2);
  }
  return sdman.ready;
}

static void stopSdPlaybackIfActive() {
  if (config.getMode() == PM_SDCARD && (player.isRunning() || player.isPaused())) {
    player.sendCommand({PR_STOP, 0});
    vTaskDelay(pdMS_TO_TICKS(150));
  }
}

static void enterFileExplorerMode() {
  if (player.isRunning() || player.isPaused()) {
    player.sendCommand({PR_STOP, 0});
  }
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
  if (config.bluetoothActive && btBridge.state().status.play == JBT_PLAY_PLAYING) {
    btBridge.sendKey(JBT_KEY_PAUSE);
  }
#endif
  if (!netserver.explorerMode || display.mode() != UPDATING) {
    netserver.explorerMode = true;
    display.putRequest(NEWMODE, UPDATING);
  }
}

static void exitFileExplorerMode() {
  if (!netserver.explorerMode) return;
  netserver.explorerMode = false;
  if (display.mode() == UPDATING) {
    display.putRequest(NEWMODE, config.bluetoothActive ? BLUETOOTH : PLAYER);
  }
}


static void reindexSDTask(void *parameter) {
  NetServer *server = static_cast<NetServer*>(parameter);
  const uint8_t clientId = server->sdReindexClientId;
  const bool resumePlayback =
      player.status() == PLAYING && !player.isPaused();

  stopSdPlaybackIfActive();
  const bool indexed = (sdman.ready || sdman.start(2)) &&
                       config.getMode() == PM_SDCARD &&
                       config.initSDPlaylist(true);
  if (indexed) {
    config.initPlaylistMode();
    if (resumePlayback && config.playlistLength() > 0) {
      player.sendCommand({PR_PLAY, config.lastStation()});
    }
    if (display.mode() == STATIONS) {
      display.currentPlItem = 1;
      display.resetQueue();
      display.putRequest(DRAWPLAYLIST, 1);
    }
    server->requestOnChange(GETINDEX, clientId);
    if (clientId > 0) {
      websocket.text(clientId, "{\"sdreindex\":1}");
    } else {
      websocket.textAll("{\"sdreindex\":1}");
    }
  } else if (clientId > 0) {
    websocket.text(clientId, "{\"sderror\":\"reindex\"}");
  } else {
    websocket.textAll("{\"sderror\":\"reindex\"}");
  }

  server->sdReindexPending = false;
  server->sdReindexRunning = false;
  vTaskDelete(NULL);
}

static String jsonEscape(const String& s) {
  String out;
  out.reserve(s.length() + 8);
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '\"') out += "\\\"";
    else if (c == '\\') out += "\\\\";
    else if (c == '\b') out += "\\b";
    else if (c == '\f') out += "\\f";
    else if (c == '\n') out += "\\n";
    else if (c == '\r') out += "\\r";
    else if (c == '\t') out += "\\t";
    else out += c;
  }
  return out;
}
struct FsUploadCtx {
  uint8_t* buf;
  size_t   bufCap;
  size_t   bufUsed;
  size_t   writtenBytes;
  size_t   expectedSize;
  bool     error;
};

static bool fsFlushUploadBuf(File& f, FsUploadCtx* ctx) {
  if (!ctx || ctx->bufUsed == 0) return true;
  if (!f) { ctx->error = true; return false; }
  size_t off = 0;
  uint8_t retries = 0;
  while (off < ctx->bufUsed) {
    size_t w = f.write(ctx->buf + off, ctx->bufUsed - off);
    if (w > 0) {
      off += w;
      ctx->writtenBytes += w;
      retries = 0;
    } else {
      if (++retries > 20) {
        ctx->error = true;
        return false;
      }
      vTaskDelay(pdMS_TO_TICKS(2));
    }
  }
  ctx->bufUsed = 0;
  return true;
}

static const char files_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="ru">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>yoRadio File Manager</title>
<style>
  :root {
    --bg: #121417; --card: #1b1f24; --border: #2d333b; --text: #e6edf3;
    --muted: #8b949e; --accent: #2f81f7; --accent-hover: #388bfd;
    --danger: #da3633; --success: #238636; --success-bg: rgba(35, 134, 54, 0.18);
  }
  * { box-sizing: border-box; margin: 0; padding: 0; font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif; }
  body { background: var(--bg); color: var(--text); padding: 16px; max-width: 960px; margin: 0 auto; }
  header { display: flex; flex-wrap: wrap; justify-content: space-between; align-items: center; gap: 10px; margin-bottom: 16px; padding-bottom: 12px; border-bottom: 1px solid var(--border); }
  h1 { font-size: 1.25rem; font-weight: 600; }
  .toolbar { display: flex; flex-wrap: wrap; gap: 8px; margin-bottom: 12px; }
  button, .btn {
    background: var(--card); color: var(--text); border: 1px solid var(--border);
    padding: 8px 12px; border-radius: 6px; cursor: pointer; font-size: 0.875rem;
    text-decoration: none; display: inline-flex; align-items: center; gap: 6px; transition: 0.15s;
  }
  button:hover, .btn:hover { border-color: var(--muted); background: #22272e; }
  button.primary { background: var(--accent); border-color: var(--accent); color: #fff; }
  button.primary:hover { background: var(--accent-hover); }
  button.success { background: var(--success); border-color: var(--success); color: #fff; }
  button.danger { color: #ff7b72; }
  button.danger:hover { background: var(--danger); color: #fff; border-color: var(--danger); }
  .path-bar {
    background: var(--card); border: 1px solid var(--border); border-radius: 6px;
    padding: 8px 12px; margin-bottom: 12px; font-family: monospace; font-size: 0.9rem;
    display: flex; justify-content: space-between; align-items: center; overflow-x: auto;
  }
  .dropzone {
    background: #161a20; border: 2px dashed #3d444d; border-radius: 10px;
    padding: 26px 16px; text-align: center; color: var(--muted);
    margin-bottom: 14px; transition: 0.2s; cursor: pointer;
    display: flex; flex-direction: column; align-items: center; gap: 8px;
  }
  .dropzone-icon { font-size: 2rem; line-height: 1; }
  .dropzone-title { font-size: 0.95rem; font-weight: 500; color: var(--text); }
  .dropzone-sub { font-size: 0.8rem; color: var(--muted); }
  .dropzone:hover { border-color: var(--muted); background: #1a1f26; }
  .dropzone.dragover { border-color: var(--accent); background: rgba(47, 129, 247, 0.12); }
  .progress-wrap {
    display: none; background: var(--card); border: 1px solid var(--border);
    border-radius: 8px; padding: 12px 14px; margin-bottom: 14px;
  }
  .progress-wrap.active { display: block; }
  .progress-info { display: flex; justify-content: space-between; font-size: 0.85rem; margin-bottom: 8px; }
  .progress-track { width: 100%; height: 10px; background: var(--bg); border-radius: 999px; overflow: hidden; border: 1px solid var(--border); }
  .progress-fill { height: 100%; width: 0%; background: linear-gradient(90deg, var(--accent), #58a6ff); transition: width 0.12s ease; }
  .banner {
    display: none; padding: 12px 14px; border-radius: 8px; margin-bottom: 14px;
    font-size: 0.9rem; font-weight: 500; align-items: center; justify-content: space-between; gap: 10px;
  }
  .banner.show { display: flex; }
  .banner.ok { background: var(--success-bg); border: 1px solid var(--success); color: #3fb950; }
  .banner.err { background: rgba(218, 54, 51, 0.18); border: 1px solid var(--danger); color: #ff7b72; }
  .banner button { padding: 2px 8px; font-size: 0.8rem; background: transparent; border-color: currentColor; color: inherit; }
  .file-list { background: var(--card); border: 1px solid var(--border); border-radius: 8px; overflow: hidden; }
  .row {
    display: grid; grid-template-columns: 1fr 90px 135px; align-items: center;
    padding: 10px 12px; border-bottom: 1px solid var(--border); gap: 8px;
  }
  .row:last-child { border-bottom: none; }
  .row.header { background: #16191d; font-weight: 600; font-size: 0.8rem; color: var(--muted); text-transform: uppercase; }
  .name { display: flex; align-items: center; gap: 8px; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .name a { color: var(--text); text-decoration: none; overflow: hidden; text-overflow: ellipsis; }
  .name a:hover { color: var(--accent); text-decoration: underline; }
  .size { font-size: 0.85rem; color: var(--muted); text-align: right; font-variant-numeric: tabular-nums; }
  .actions { display: flex; justify-content: flex-end; gap: 6px; }
  .actions button { padding: 4px 8px; font-size: 0.8rem; }
  #status { margin-top: 10px; font-size: 0.85rem; color: var(--muted); min-height: 20px; }
  .modal { display: none; position: fixed; inset: 0; background: rgba(0,0,0,0.75); z-index: 100; padding: 16px; align-items: center; justify-content: center; }
  .modal.open { display: flex; }
  .modal-box { background: var(--card); border: 1px solid var(--border); border-radius: 8px; width: 100%; max-width: 800px; display: flex; flex-direction: column; max-height: 90vh; }
  .modal-head { padding: 12px 16px; border-bottom: 1px solid var(--border); display: flex; justify-content: space-between; align-items: center; }
  .modal-body { padding: 12px 16px; flex: 1; display: flex; flex-direction: column; }
  textarea {
    width: 100%; height: 55vh; background: var(--bg); color: var(--text); border: 1px solid var(--border);
    border-radius: 6px; padding: 10px; font-family: monospace; font-size: 0.9rem; resize: vertical;
  }
  .modal-foot { padding: 12px 16px; border-top: 1px solid var(--border); display: flex; justify-content: flex-end; gap: 8px; }
  @media (max-width: 600px) {
    .row { grid-template-columns: 1fr 70px 110px; padding: 8px; }
    .actions button { padding: 4px 6px; }
  }
</style>
</head>
<body>
<header>
  <h1>📁 yoRadio Storage</h1>
  <div style="display:flex; flex-wrap:wrap; gap:8px;">
    <button class="success" onclick="reindexPlaylists()">🔄 Reindex Playlists</button>
    <a class="btn" href="/settings.html">⚙️ Settings</a>
    <a class="btn primary" href="/">📻 Player</a>
  </div>
</header>
<div class="toolbar">
  <button onclick="goRoot()">🏠 Root</button>
  <button onclick="goUp()">⬆️ Up</button>
  <button onclick="createFolder()">➕ New Folder</button>
  <button onclick="createNewFile()">📝 New File</button>
  <button class="primary" onclick="document.getElementById('fileInput').click()">📤 Select Files</button>
  <input type="file" id="fileInput" multiple style="display:none" onchange="uploadFiles(this.files)">
</div>
<div class="path-bar">
  <span id="currentPath">/</span>
  <span id="itemCount" style="color:var(--muted); font-size:0.8rem;"></span>
</div>
<div class="dropzone" id="dropzone" onclick="document.getElementById('fileInput').click()">
  <div class="dropzone-icon">📥</div>
  <div class="dropzone-title">Окно загрузки: перетащите файлы сюда</div>
  <div class="dropzone-sub">или нажмите на это окно, чтобы выбрать файлы с устройства</div>
</div>
<div class="progress-wrap" id="progressWrap">
  <div class="progress-info">
    <span id="progressLabel">Загрузка...</span>
    <span id="progressPct">0%</span>
  </div>
  <div class="progress-track">
    <div class="progress-fill" id="progressFill"></div>
  </div>
</div>
<div class="banner" id="banner">
  <span id="bannerText"></span>
  <button onclick="hideBanner()">✕</button>
</div>
<div class="file-list">
  <div class="row header">
    <div>Имя</div>
    <div style="text-align:right">Размер</div>
    <div style="text-align:right">Действия</div>
  </div>
  <div id="listBody"></div>
</div>
<div id="status"></div>
<div class="modal" id="editorModal">
  <div class="modal-box">
    <div class="modal-head">
      <strong id="editorTitle">Редактор</strong>
      <button onclick="closeEditor()">✕</button>
    </div>
    <div class="modal-body">
      <textarea id="editorArea" spellcheck="false"></textarea>
    </div>
    <div class="modal-foot">
      <button onclick="closeEditor()">Отмена</button>
      <button class="primary" onclick="saveEditor()">💾 Сохранить</button>
    </div>
  </div>
</div>
<script>
let currentDir = '/';
let editingPath = '';
let bannerTimer = null;

function setStatus(msg, isErr = false) {
  const el = document.getElementById('status');
  el.style.color = isErr ? '#ff7b72' : '#8b949e';
  el.textContent = msg;
}
function showBanner(msg, isErr = false) {
  const b = document.getElementById('banner');
  b.className = 'banner show ' + (isErr ? 'err' : 'ok');
  document.getElementById('bannerText').textContent = (isErr ? '❌ ' : '✅ ') + msg;
  if (bannerTimer) clearTimeout(bannerTimer);
  if (!isErr) bannerTimer = setTimeout(hideBanner, 6000);
}
function hideBanner() { document.getElementById('banner').classList.remove('show'); }
function formatSize(bytes) {
  if (bytes < 1000) return bytes + ' B';
  if (bytes < 1000000) return (bytes / 1000).toFixed(1) + ' KB';
  return (bytes / 1000000).toFixed(2) + ' MB';
}


function isEditable(name) { return /\.(txt|csv|m3u|m3u8|json|cfg|ini|log)$/i.test(name); }
function joinPath(dir, name) { return (dir === '/' ? '' : dir) + '/' + name; }
async function loadDir(dir = '/') {
  if (!dir.startsWith('/')) dir = '/' + dir;
  if (dir.length > 1 && dir.endsWith('/')) dir = dir.slice(0, -1);
  setStatus('Загрузка списка...');
  try {
    const res = await fetch('/api/fs/list?dir=' + encodeURIComponent(dir));
    if (!res.ok) throw new Error(await res.text());
    const items = await res.json();
    currentDir = dir;
    document.getElementById('currentPath').textContent = currentDir;
    document.getElementById('itemCount').textContent = items.length + ' элем.';
    items.sort((a, b) => (a.dir !== b.dir) ? (b.dir - a.dir) : a.name.localeCompare(b.name, undefined, { sensitivity: 'base' }));

    const body = document.getElementById('listBody');
    body.innerHTML = '';
    if (items.length === 0) {
      body.innerHTML = '<div style="padding:16px; text-align:center; color:var(--muted);">Папка пуста</div>';
    } else {
      items.forEach(item => {
        const fullPath = joinPath(currentDir, item.name);
        const row = document.createElement('div');
        row.className = 'row';

        const nameDiv = document.createElement('div');
        nameDiv.className = 'name';
        const link = document.createElement('a');
        link.textContent = item.name;
        if (item.dir) {
          link.href = '#';
          link.onclick = (e) => { e.preventDefault(); loadDir(fullPath); };
          nameDiv.innerHTML = '<span>📁</span>';
        } else {
          link.href = '/api/fs/download?path=' + encodeURIComponent(fullPath);
          link.download = item.name;
          nameDiv.innerHTML = '<span>📄</span>';
        }
        nameDiv.appendChild(link);

        const sizeDiv = document.createElement('div');
        sizeDiv.className = 'size';
        sizeDiv.textContent = item.dir ? 'DIR' : formatSize(item.size);

        const actDiv = document.createElement('div');
        actDiv.className = 'actions';
        if (!item.dir && isEditable(item.name)) {
          const editBtn = document.createElement('button');
          editBtn.textContent = '✏️';
          editBtn.onclick = () => openEditor(fullPath);
          actDiv.appendChild(editBtn);
        }
        if (!item.dir) {
          const dlBtn = document.createElement('button');
          dlBtn.textContent = '⬇️';
          dlBtn.onclick = () => window.location.href = '/api/fs/download?path=' + encodeURIComponent(fullPath);
          actDiv.appendChild(dlBtn);
        }
        const delBtn = document.createElement('button');
        delBtn.className = 'danger';
        delBtn.textContent = '🗑️';
        delBtn.onclick = () => deleteItem(fullPath, item.dir);
        actDiv.appendChild(delBtn);

        row.append(nameDiv, sizeDiv, actDiv);
        body.appendChild(row);
      });
    }
    setStatus('Готово');
  } catch (e) {
    setStatus('Ошибка: ' + e.message, true);
  }
}

function goRoot() { loadDir('/'); }
function goUp() {
  if (currentDir === '/') return;
  const idx = currentDir.lastIndexOf('/');
  loadDir(idx <= 0 ? '/' : currentDir.slice(0, idx));
}

async function createFolder() {
  const name = prompt('Имя новой папки:');
  if (!name || !name.trim()) return;
  const res = await fetch('/api/fs/mkdir?path=' + encodeURIComponent(joinPath(currentDir, name.trim())), { method: 'POST' });
  if (res.ok) loadDir(currentDir);
  else showBanner('Ошибка создания папки: ' + await res.text(), true);
}

async function deleteItem(path, isDir) {
  if (!confirm(`Удалить ${isDir ? 'папку' : 'файл'} "${path}"?`)) return;
  const res = await fetch(`/api/fs/delete?path=${encodeURIComponent(path)}&dir=${isDir ? 1 : 0}`, { method: 'POST' });
  if (res.ok) loadDir(currentDir);
  else showBanner('Ошибка удаления (папка должна быть пустой): ' + await res.text(), true);
}

function uploadSingleFile(file, dir, index, total) {
  return new Promise((resolve, reject) => {
    const xhr = new XMLHttpRequest();
    const fd = new FormData();
    fd.append('file', file, file.name);
    const pWrap = document.getElementById('progressWrap');
    const pLabel = document.getElementById('progressLabel');
    const pPct = document.getElementById('progressPct');
    const pFill = document.getElementById('progressFill');
    const fileSize = file.size;

    pWrap.classList.add('active');
    pLabel.textContent = `Файл ${index + 1} из ${total}: ${file.name}`;
    pPct.textContent = `0% (0 B / ${formatSize(fileSize)})`;
    pFill.style.width = '0%';

    xhr.upload.onprogress = (e) => {
      if (e.lengthComputable && e.total > 0) {
        const ratio = Math.min(1, e.loaded / e.total);
        const pct = Math.round(ratio * 100);
        const sentBytes = Math.round(ratio * fileSize);
        pFill.style.width = pct + '%';
        pPct.textContent = `${pct}% (${formatSize(sentBytes)} / ${formatSize(fileSize)})`;
      }
    };
        xhr.onload = () => (xhr.status >= 200 && xhr.status < 300) ? resolve() : reject(new Error(xhr.responseText || `HTTP ${xhr.status}`));
    xhr.onerror = () => reject(new Error('Сетевая ошибка'));
    xhr.open('POST', `/api/fs/upload?dir=${encodeURIComponent(dir)}&size=${file.size}`);
    xhr.send(fd);
  });
}

async function uploadFiles(files) {

  if (!files || !files.length) return;
  hideBanner();
  const total = files.length;
  try {
    for (let i = 0; i < total; i++) {
      setStatus(`Загрузка (${i + 1}/${total}): ${files[i].name}...`);
      await uploadSingleFile(files[i], currentDir, i, total);
    }
    document.getElementById('progressWrap').classList.remove('active');
    document.getElementById('fileInput').value = '';
    showBanner(total === 1 ? `Файл "${files[0].name}" успешно загружен!` : `Загрузка завершена! Файлов: ${total}`);
    loadDir(currentDir);
  } catch (e) {
    document.getElementById('progressWrap').classList.remove('active');
    document.getElementById('fileInput').value = '';
    showBanner(`Ошибка загрузки: ${e.message}`, true);
  }
}

async function openEditor(path) {
  const res = await fetch('/api/fs/download?path=' + encodeURIComponent(path) + '&_=' + Date.now());
  if (!res.ok) return showBanner('Не удалось открыть файл', true);
  editingPath = path;
  document.getElementById('editorTitle').textContent = path;
  document.getElementById('editorArea').value = await res.text();
  document.getElementById('editorModal').classList.add('open');
}

function createNewFile() {
  const name = prompt('Имя нового файла (например, playlist.m3u):');
  if (!name || !name.trim()) return;
  editingPath = joinPath(currentDir, name.trim());
  document.getElementById('editorTitle').textContent = editingPath + ' (новый)';
  document.getElementById('editorArea').value = '';
  document.getElementById('editorModal').classList.add('open');
}

function closeEditor() { document.getElementById('editorModal').classList.remove('open'); }

async function saveEditor() {
  const idx = editingPath.lastIndexOf('/');
  const dir = idx <= 0 ? '/' : editingPath.slice(0, idx);
  const name = editingPath.slice(idx + 1);
  const fd = new FormData();
  fd.append('file', new Blob([document.getElementById('editorArea').value], { type: 'text/plain;charset=utf-8' }), name);
  const res = await fetch('/api/fs/upload?dir=' + encodeURIComponent(dir), { method: 'POST', body: fd });
  if (res.ok) { closeEditor(); showBanner(`Файл "${name}" сохранён!`); loadDir(currentDir); }
  else showBanner('Ошибка сохранения: ' + await res.text(), true);
}

async function reindexPlaylists() {
  setStatus('Переиндексация плейлистов...');
  const res = await fetch('/api/fs/reindex', { method: 'POST' });
  if (res.ok) showBanner('Плейлисты успешно переиндексированы!');
  else showBanner('Ошибка переиндексации: ' + await res.text(), true);
}

const dz = document.getElementById('dropzone');
dz.addEventListener('dragover', e => { e.preventDefault(); dz.classList.add('dragover'); });
dz.addEventListener('dragleave', () => dz.classList.remove('dragover'));
dz.addEventListener('drop', e => { e.preventDefault(); dz.classList.remove('dragover'); if (e.dataTransfer.files.length) uploadFiles(e.dataTransfer.files); });
window.addEventListener('pagehide', () => navigator.sendBeacon('/api/fs/exit'));
loadDir('/');
</script>

</body>
</html>
)rawliteral";

#endif

bool NetServer::begin(bool quiet) {
  if(network.status==SDREADY) return true;
  if(!quiet) Serial.print("##[BOOT]#\tnetserver.begin\t");
  importRequest = IMDONE;
  irRecordEnable = false;
  playerBufMax = psramInit()?300000:1600 * config.store.abuff;
  nsQueue = xQueueCreate( 20, sizeof( nsRequestParams_t ) );
  while(nsQueue==NULL){;}

  webserver.on("/", HTTP_ANY, handleIndex);
  webserver.onNotFound(handleNotFound);
  webserver.onFileUpload(handleUpload);
#if defined(USE_SD) || defined(USE_USB_HOST)
  webserver.on("/files", HTTP_GET, [](AsyncWebServerRequest *request) {
    enterFileExplorerMode();
    request->send_P(200, "text/html; charset=utf-8", files_html);
  });

  webserver.on("/api/fs/list", HTTP_GET, [](AsyncWebServerRequest *request) {
    enterFileExplorerMode();
    if (!ensureStorageMounted()) { request->send(503, "text/plain", "Storage busy or not ready"); return; }

    String dir = request->hasParam("dir") ? request->getParam("dir")->value() : "/";
    if (!dir.startsWith("/")) dir = "/" + dir;
    if (dir.length() > 1 && dir.endsWith("/")) dir.remove(dir.length() - 1);

    File root = sdman.open(dir.c_str());
    if (!root || !root.isDirectory()) {
      if (root) root.close();
      request->send(404, "text/plain", "Directory not found");
      return;
    }

    String json = "[";
    bool first = true;
    File entry = root.openNextFile();
    while (entry) {
      String name = String(entry.name());
      int slash = name.lastIndexOf('/');
      if (slash >= 0) name = name.substring(slash + 1);
      if (name.length() > 0 && !name.startsWith(".")) {
        if (!first) json += ",";
        first = false;
        json += "{\"name\":\"" + jsonEscape(name) + "\",\"dir\":" + String(entry.isDirectory() ? "true" : "false") + ",\"size\":" + String(entry.isDirectory() ? 0 : entry.size()) + "}";
      }
      entry.close();
      entry = root.openNextFile();
    }
    root.close();
    json += "]";
    request->send(200, "application/json; charset=utf-8", json);
  });

  webserver.on("/api/fs/mkdir", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (!request->hasParam("path")) { request->send(400, "text/plain", "Missing path"); return; }
    if (!ensureStorageMounted()) { request->send(503, "text/plain", "Storage busy or not ready"); return; }
    stopSdPlaybackIfActive();
    String path = request->getParam("path")->value();
    if (!path.startsWith("/")) path = "/" + path;
    bool ok = sdman.mkdir(path.c_str());
    request->send(ok ? 200 : 500, "text/plain", ok ? "OK" : "mkdir failed");
  });

  webserver.on("/api/fs/delete", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (!request->hasParam("path")) { request->send(400, "text/plain", "Missing path"); return; }
    if (!ensureStorageMounted()) { request->send(503, "text/plain", "Storage busy or not ready"); return; }
    stopSdPlaybackIfActive();
    String path = request->getParam("path")->value();
    if (!path.startsWith("/")) path = "/" + path;
    bool isDir = request->hasParam("dir") && request->getParam("dir")->value() == "1";
    bool ok = isDir ? sdman.rmdir(path.c_str()) : sdman.remove(path.c_str());
    request->send(ok ? 200 : 500, "text/plain", ok ? "OK" : "Delete failed");
  });

  webserver.on("/api/fs/download", HTTP_GET, [](AsyncWebServerRequest *request) {
    if (!request->hasParam("path")) { request->send(400, "text/plain", "Missing path"); return; }
    if (!ensureStorageMounted()) { request->send(503, "text/plain", "Storage busy or not ready"); return; }
    String path = request->getParam("path")->value();
    if (!path.startsWith("/")) path = "/" + path;
    if (!sdman.exists(path.c_str())) { request->send(404, "text/plain", "File not found"); return; }
    netserver.chunkedHtmlPage("application/octet-stream", request, path.c_str());
  });

  webserver.on("/api/fs/upload", HTTP_POST,
    [](AsyncWebServerRequest *request) {
      FsUploadCtx* ctx = (FsUploadCtx*)request->_tempObject;
      bool ok = (ctx != nullptr) && !ctx->error &&
                (ctx->expectedSize == 0 || ctx->writtenBytes == ctx->expectedSize);
      size_t written = ctx ? ctx->writtenBytes : 0;
      size_t expected = ctx ? ctx->expectedSize : 0;
      if (ctx) {
        if (ctx->buf) free(ctx->buf);
        delete ctx;
        request->_tempObject = nullptr;
      }
      if (ok) {
        request->send(200, "text/plain", "OK");
      } else {
        char err[96];
        snprintf(err, sizeof(err), "Incomplete write: %u of %u bytes", (unsigned)written, (unsigned)expected);
        request->send(500, "text/plain", err);
      }
    },
    [](AsyncWebServerRequest *request, String filename, size_t index, uint8_t *data, size_t len, bool final) {
      if (index == 0) {
        FsUploadCtx* ctx = new FsUploadCtx();
        ctx->bufCap = 16384;
        ctx->buf = (uint8_t*)(psramFound() ? ps_malloc(ctx->bufCap) : malloc(ctx->bufCap));
        if (!ctx->buf) {
          ctx->bufCap = 4096;
          ctx->buf = (uint8_t*)malloc(ctx->bufCap);
        }
        ctx->bufUsed = 0;
        ctx->writtenBytes = 0;
        ctx->expectedSize = request->hasParam("size") ? (size_t)strtoul(request->getParam("size")->value().c_str(), nullptr, 10) : 0;
        ctx->error = (ctx->buf == nullptr);
        request->_tempObject = ctx;

        if (ctx->error || !ensureStorageMounted()) {
          ctx->error = true;
          return;
        }
        stopSdPlaybackIfActive();
        #ifndef NETSERVER_LOOP1
        display.lock();
        #endif

        String dir = request->hasParam("dir") ? request->getParam("dir")->value() : "/";
        if (!dir.startsWith("/")) dir = "/" + dir;
        if (dir.length() > 1 && dir.endsWith("/")) dir.remove(dir.length() - 1);

        int slash = filename.lastIndexOf('/');
        if (slash >= 0) filename = filename.substring(slash + 1);
        int bslash = filename.lastIndexOf('\\');
        if (bslash >= 0) filename = filename.substring(bslash + 1);

        String fullPath = (dir == "/" ? "" : dir) + "/" + filename;
        if (sdman.exists(fullPath.c_str())) sdman.remove(fullPath.c_str());
        request->_tempFile = sdman.open(fullPath.c_str(), "w", true);
        if (!request->_tempFile) {
          ctx->error = true;
          #ifndef NETSERVER_LOOP1
          display.unlock();
          #endif
          return;
        }
      }

      FsUploadCtx* ctx = (FsUploadCtx*)request->_tempObject;
      if (len && ctx && !ctx->error && request->_tempFile) {
        size_t pos = 0;
        while (pos < len) {
          size_t space = ctx->bufCap - ctx->bufUsed;
          size_t copyLen = (len - pos < space) ? (len - pos) : space;
          memcpy(ctx->buf + ctx->bufUsed, data + pos, copyLen);
          ctx->bufUsed += copyLen;
          pos += copyLen;
          if (ctx->bufUsed == ctx->bufCap) {
            if (!fsFlushUploadBuf(request->_tempFile, ctx)) break;
          }
        }
      }

      if (final) {
        if (ctx && !ctx->error && request->_tempFile) {
          fsFlushUploadBuf(request->_tempFile, ctx);
        }
        if (request->_tempFile) {
          request->_tempFile.flush();
          request->_tempFile.close();
        }
        #ifndef NETSERVER_LOOP1
        display.unlock();
        #endif
      }
    }
  );

webserver.on("/api/fs/exit", HTTP_POST, [](AsyncWebServerRequest *request) {
  exitFileExplorerMode();
  request->send(200, "text/plain", "OK");
});


    webserver.on("/api/fs/reindex", HTTP_POST, [](AsyncWebServerRequest *request) {
      if (netserver.sdReindexPending || netserver.sdReindexRunning) {
        request->send(409, "text/plain", "Reindex already running");
        return;
      }
      if (!ensureStorageMounted()) { request->send(503, "text/plain", "Storage busy or not ready"); return; }
    netserver.sdReindexClientId = 0;
    netserver.sdReindexPending = true;
    request->send(200, "text/plain", "Reindex started");
  });

#endif


  webserver.serveStatic("/", SPIFFS, "/www/").setCacheControl("max-age=31536000");
#ifdef CORS_DEBUG
  DefaultHeaders::Instance().addHeader(F("Access-Control-Allow-Origin"), F("*"));
  DefaultHeaders::Instance().addHeader(F("Access-Control-Allow-Headers"), F("content-type"));
#endif
  webserver.begin();
  websocket.onEvent(onWsEvent);
  webserver.addHandler(&websocket);
  if(!quiet) Serial.println("done");
  return true;
}

size_t NetServer::chunkedHtmlPageCallback(uint8_t* buffer, size_t maxLen, size_t index){
  File requiredfile;
  bool sdpl = strcmp(netserver.chunkedPathBuffer, PLAYLIST_SD_PATH) == 0;
#ifdef USE_SD
  sdpl = sdpl || strncmp(netserver.chunkedPathBuffer, SD_PLAYLISTS_DIR "/",
                         strlen(SD_PLAYLISTS_DIR) + 1) == 0;
#endif
  if(sdpl){
    requiredfile = config.SDPLFS()->open(netserver.chunkedPathBuffer, "r");
  }else if(SPIFFS.exists(netserver.chunkedPathBuffer)){
    requiredfile = SPIFFS.open(netserver.chunkedPathBuffer, "r");
  }
#if defined(USE_SD) || defined(USE_USB_HOST)
  else if(sdman.ready && sdman.exists(netserver.chunkedPathBuffer)){
    requiredfile = sdman.open(netserver.chunkedPathBuffer, "r");
  }
#endif
  if (!requiredfile) {
    #ifndef NETSERVER_LOOP1
    display.unlock();
    #endif
    return 0;
  }
  size_t filesize = requiredfile.size();
  size_t needread = filesize - index;
  if (!needread) {
    requiredfile.close();
    #ifndef NETSERVER_LOOP1
    display.unlock();
    #endif
    return 0;
  }
  #ifdef MAX_PL_READ_BYTES
    if(maxLen>MAX_PL_READ_BYTES) maxLen=MAX_PL_READ_BYTES;
  #endif
  size_t canread = (needread > maxLen) ? maxLen : needread;
  requiredfile.seek(index, SeekSet);
  requiredfile.read(buffer, canread);
  index += canread;
  if (requiredfile) requiredfile.close();
  return canread;
}


void NetServer::chunkedHtmlPage(const String& contentType, AsyncWebServerRequest *request, const char * path) {
  memset(chunkedPathBuffer, 0, sizeof(chunkedPathBuffer));
  strlcpy(chunkedPathBuffer, path, sizeof(chunkedPathBuffer)-1);
  AsyncWebServerResponse *response;
  #ifndef NETSERVER_LOOP1
  display.lock();
  #endif
  response = request->beginChunkedResponse(contentType, chunkedHtmlPageCallback);
  response->addHeader("Cache-Control","max-age=31536000");
  request->send(response);
}

#ifndef DSP_NOT_FLIPPED
  #define DSP_CAN_FLIPPED true
#else
  #define DSP_CAN_FLIPPED false
#endif
#if !defined(HIDE_WEATHER) && (!defined(DUMMYDISPLAY) && !defined(USE_NEXTION))
  #define SHOW_WEATHER  true
#else
  #define SHOW_WEATHER  false
#endif

const char *getFormat(BitrateFormat _format) {
  switch (_format) {
    case BF_MP3:  return "MP3";
    case BF_AAC:  return "AAC";
    case BF_FLAC: return "FLC";
    case BF_OGG:  return "OGG";
    case BF_WAV:  return "WAV";
    case BF_VOR:  return "VOR";
    case BF_OPU:  return "OPU";
    default:      return "bitrate";
  }
}

void NetServer::processQueue(){
  if(nsQueue==NULL) return;
  nsRequestParams_t request;
  if(xQueueReceive(nsQueue, &request, NS_QUEUE_TICKS)){
    uint8_t clientId = request.clientId;
    wsBuf[0]='\0';
    switch (request.type) {
      case PLAYLIST:        getPlaylist(clientId); break;
      case PLAYLISTSAVED:   {
        #ifdef USE_SD
        if(config.getMode()==PM_SDCARD) {
          config.initSDPlaylist();
        }
        #endif
        if(config.getMode()==PM_WEB){
          config.indexPlaylist(); 
          config.initPlaylist(); 
        }
        getPlaylist(clientId); break;
      }
      case GETACTIVE: {
          bool dbgact = false, nxtn=false;
          nsBuf[0]='\0';
          APPEND_GROUP("group_wifi");
                    if (network.status == CONNECTED) {
                                                                APPEND_GROUP("group_system");
          #if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
                                                                APPEND_GROUP("group_bt");
          #endif

                                                                APPEND_GROUP("group_system");
            if (BRIGHTNESS_PIN != 255 || DSP_CAN_FLIPPED || DSP_MODEL == DSP_NOKIA5110 || dbgact)    APPEND_GROUP("group_display");
          #ifdef USE_NEXTION
                                                                APPEND_GROUP("group_nextion");
            if (!SHOW_WEATHER || dbgact)                        APPEND_GROUP("group_weather");
            nxtn=true;
          #endif
                                                              #if defined(LCD_I2C) || defined(DSP_OLED)
                                                                APPEND_GROUP("group_oled");
                                                              #endif
                                                              #if !defined(HIDE_VU) && !defined(DUMMYDISPLAY)
                                                                APPEND_GROUP("group_vu");
                                                              #endif
            if (BRIGHTNESS_PIN != 255 || nxtn || dbgact)        APPEND_GROUP("group_brightness");
            if (DSP_CAN_FLIPPED || dbgact)                      APPEND_GROUP("group_tft");
            if (TS_MODEL != TS_MODEL_UNDEFINED || dbgact)       APPEND_GROUP("group_touch");
            if (DSP_MODEL == DSP_NOKIA5110)                     APPEND_GROUP("group_nokia");
                                                                APPEND_GROUP("group_timezone");
            if (SHOW_WEATHER || dbgact)                         APPEND_GROUP("group_weather");
                                                                APPEND_GROUP("group_controls");
																APPEND_GROUP("group_timer");
            if (ENC_BTNL != 255 || ENC2_BTNL != 255 || dbgact)  APPEND_GROUP("group_encoder");
            if (IR_PIN != 255 || dbgact)                        APPEND_GROUP("group_ir");
            if (!psramInit())                                   APPEND_GROUP("group_buffer");
                                                              #if RTCSUPPORTED
                                                                APPEND_GROUP("group_rtc");
                                                              #else
                                                                APPEND_GROUP("group_wortc");
                                                              #endif
          }
          size_t len = strlen(nsBuf);
          if (len > 0 && nsBuf[len - 1] == ',') nsBuf[len - 1] = '\0';
          
          snprintf(wsBuf, sizeof(wsBuf), "{\"act\":[%s]}", nsBuf);
          break;
        }
      case GETINDEX:      {
          requestOnChange(STATION, clientId); 
          requestOnChange(TITLE, clientId); 
          requestOnChange(VOLUME, clientId); 
          requestOnChange(EQUALIZER, clientId); 
          requestOnChange(BALANCE, clientId); 
          requestOnChange(BITRATE, clientId); 
          requestOnChange(MODE, clientId); 
                    requestOnChange(SDINIT, clientId);
          requestOnChange(GETPLAYERMODE, clientId);
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
          btBridge.sendStatusToWs();
#endif
          if (config.getMode()==PM_SDCARD) { requestOnChange(SDPOS, clientId); requestOnChange(SDLEN, clientId); requestOnChange(SDSNUFFLE, clientId); } 
          return;
 
          break;
        }
 case GETSYSTEM:     sprintf (wsBuf, "{\"sst\":%d,\"aif\":%d,\"vu\":%d,\"usbhost\":%d,\"softr\":%d,\"vut\":%d,\"vufs\":%d,\"svufs\":%d,\"vuagc\":%d,\"vusens\":%d,\"mdns\":\"%s\",\"batt\":%d,\"voltg\":%d,\"bofs\":%.3f,\"ipaddr\":\"%s\", \"abuff\": %d, \"telnet\": %d, \"watchdog\": %d,\"mutebtdelay\":%u }",
                             config.store.smartstart != 2, 
                             config.store.audioinfo, 
                             config.store.vumeter, 
                             config.store.usbHostMode,
                             config.store.softapdelay,
                             config.vuThreshold,
                             config.store.vufadespeed,
                             config.store.screensaverVufadespeed,
                             config.store.vuAgcPreset,
                             config.store.vuSensitivity,
                             config.store.mdnsname,
                             config.store.batteryon,
                             config.store.voltageon,
                             config.store.batoffset,
                             config.ipToStr(WiFi.localIP()),
                             config.store.abuff,
                             config.store.telnet,
                             config.store.watchdog,
                             (unsigned)config.store.muteBtDelay);
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
                             btBridge.requestStatus();
							 btBridge.sendStatusToWs();
#endif
                             break;


                  case GETSCREEN: {
          const uint8_t scrVuType = !config.store.screensaverPlayingEnabled ? 0
              : (config.store.screensaverPlayingBlank ? 4
                  : (config.store.screensaverPlayingVu ? (config.store.screensaverPlaying6E5C ? 3 : 2) : 1));
          const uint8_t scrStopType = config.store.screensaverEnabled
              ? (config.store.screensaverBlank + 1) : 0;

          sprintf (wsBuf, "{\"flip\":%d,\"inv\":%d,\"nump\":%d,\"tsf\":%d,\"tsd\":%d,\"dspon\":%d,\"br\":%d,\"con\":%d,\"scre\":%d,\"scrt\":%d,\"scrb\":%d,\"scrstoptype\":%d,\"scrpe\":%d,\"scrpt\":%d,\"scrpb\":%d,\"scrpvu\":%d,\"scr6e5c\":%d,\"scrvutype\":%d,\"scr6e5cstyle\":%d,\"scr6e5ccycle\":%d,\"fadr\":%d,\"fmin\":%d,\"fadt\":%d}", 
                              config.store.flipscreen, 
                              config.store.invertdisplay, 
                              config.store.numplaylist, 
                              config.store.fliptouch, 
                              config.store.dbgtouch, 
                              config.store.dspon, 
                              config.store.brightness, 
                              config.store.contrast,
                              config.store.screensaverEnabled,
                              config.store.screensaverTimeout,
                              config.store.screensaverBlank,
                              scrStopType,
                              config.store.screensaverPlayingEnabled,
                              config.store.screensaverPlayingTimeout,
                              config.store.screensaverPlayingBlank,
                              config.store.screensaverPlayingVu,
                              config.store.screensaverPlaying6E5C,
                              scrVuType,
                              config.store.screensaver6E5CStyle,
                              config.store.screensaver6E5CCycleMin,
                              config.store.faderon,
                              config.store.fadermin,
                              config.store.fadertimeout);
          break;
      }




      case GETTIMEZONE:   sprintf (wsBuf, "{\"tzh\":%d,\"tzm\":%d,\"sntp1\":\"%s\",\"sntp2\":\"%s\", \"timeint\":%d,\"timeintrtc\":%d}", 
                                  config.store.tzHour, 
                                  config.store.tzMin, 
                                  config.store.sntp1, 
                                  config.store.sntp2,
                                  config.store.timeSyncInterval,
                                  config.store.timeSyncIntervalRTC); 
                                  break;
      case GETWEATHER:    sprintf (wsBuf, "{\"wen\":%d,\"wlat\":\"%s\",\"wlon\":\"%s\",\"grndl\":%d,\"wkey\":\"%s\",\"wint\":%d}", 
                                  config.store.showweather, 
                                  config.store.weatherlat, 
                                  config.store.weatherlon, 
                                  config.store.grndlevel,
                                  config.store.weatherkey, 
                                  config.store.weatherSyncInterval);
                                  break;
    case GETCONTROLS:   sprintf (wsBuf, "{\"vols\":%d,\"enca\":%d,\"irtl\":%d,\"skipup\":%d,\"autoStartTime\":\"%s\",\"autoStopTime\":\"%s\",\"autoTimerEnabled\":%d,\"autoTimerStation\":%d,\"autoTimerVolume\":%d,\"autoTimerDays\":%u,\"autoTimerStopAlways\":%d,\"autoTimerFadeOutSec\":%u,\"autoTimerSource\":%u}",
                                  config.store.volsteps,
                                  config.store.encacc,
                                  config.store.irtlp,
                                  config.store.skipPlaylistUpDown,
                                  config.store.autoStartTime[0] ? config.store.autoStartTime : "",
                                  config.store.autoStopTime[0] ? config.store.autoStopTime : "",
                                  config.store.autoTimerEnabled,
                                  config.store.autoTimerStation,
                                  config.store.autoTimerVolume,
                                  (unsigned)(config.store.autoTimerDays & 0x7F),
                                  config.store.autoTimerStopAlways,
                                  (unsigned)config.store.autoTimerFadeOutSec,
                                  (unsigned)config.store.autoTimerSource);
                                  break;

      case DSPON:         sprintf (wsBuf, "{\"dspontrue\":%d}", 1); break;
      case STATION:       requestOnChange(STATIONNAME, clientId); requestOnChange(ITEM, clientId); break;
      case STATIONNAME:   sprintf (wsBuf, "{\"payload\":[{\"id\":\"nameset\", \"value\": \"%s\"}]}", config.station.name); break;
      case ITEM:          sprintf (wsBuf, "{\"current\": %d}", config.lastStation()); break;
      case TITLE:         sprintf (wsBuf, "{\"payload\":[{\"id\":\"meta\", \"value\": \"%s\"}]}", config.station.title); telnet.printf("##CLI.META#: %s\n> ", config.station.title); break;
      case VOLUME:        sprintf (wsBuf, "{\"payload\":[{\"id\":\"volume\", \"value\": %d}]}", config.store.volume); telnet.printf("##CLI.VOL#: %d\n", config.store.volume); break;
      case NRSSI:         sprintf (wsBuf, "{\"payload\":[{\"id\":\"rssi\", \"value\": %d}, {\"id\":\"heap\", \"value\": %d}]}", rssi, (player.isRunning() && config.store.audioinfo)?(int)(100*player.inBufferFilled()/playerBufMax):0); break;
      case SDPOS:         sprintf (wsBuf, "{\"sdpos\": %lu,\"sdend\": %lu,\"sdtpos\": %lu,\"sdtend\": %lu}", 
                                  player.getAudioFilePosition(),
                                  player.getFileSize(), 
                                  player.getAudioCurrentTime(), 
                                  player.getAudioFileDuration()); 
                                  break;
      case SDLEN:         sprintf (wsBuf, "{\"sdmin\": %lu,\"sdmax\": %lu}", player.sd_min, player.sd_max); break;
      case SDSNUFFLE:     sprintf (wsBuf, "{\"snuffle\": %d}", config.store.sdsnuffle); break;
      case BITRATE:       sprintf (wsBuf, "{\"payload\":[{\"id\":\"bitrate\", \"value\": %d}, {\"id\":\"fmt\", \"value\": \"%s\"}]}", config.station.bitrate, getFormat(config.configFmt)); break;
      case MODE:          sprintf (wsBuf, "{\"payload\":[{\"id\":\"playerwrap\", \"value\": \"%s\"}]}", player.status() == PLAYING ? "playing" : "stopped"); telnet.info(); break;
      case EQUALIZER:     sprintf (wsBuf, "{\"payload\":[{\"id\":\"bass\", \"value\": %d}, {\"id\": \"middle\", \"value\": %d}, {\"id\": \"trebble\", \"value\": %d}]}", config.store.bass, config.store.middle, config.store.trebble); break;
      case BALANCE:       sprintf (wsBuf, "{\"payload\":[{\"id\": \"balance\", \"value\": %d}]}", config.store.balance); break;
      case SDINIT:        sprintf (wsBuf, "{\"sdinit\": %d}", SDC_CS!=255 || config.store.usbHostMode); break;
      case GETPLAYERMODE:
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
        if(config.bluetoothActive) {
          if (config.getMode() == PM_SDCARD) {
            snprintf(wsBuf, sizeof(wsBuf),
                     "{\"playermode\":\"modebt\",\"playmode\":%d,\"sdpl\":%u,\"sdplpath\":\"%s\"}",
                     config.getMode(), config.store.lastSdPlaylist, SD_PLAYLISTS_LIST);
          } else {
            sprintf (wsBuf, "{\"playermode\":\"modebt\",\"playmode\":%d}", config.getMode());
          }
        } else if (config.getMode() == PM_SDCARD) {
          snprintf(wsBuf, sizeof(wsBuf),
                   "{\"playermode\":\"modesd\",\"sdpl\":%u,\"sdplpath\":\"%s\"}",
                   config.store.lastSdPlaylist, SD_PLAYLISTS_LIST);
        } else {
          sprintf (wsBuf, "{\"playermode\":\"modeweb\"}");
        }
#else
        if (config.getMode() == PM_SDCARD) {
          snprintf(wsBuf, sizeof(wsBuf),
                   "{\"playermode\":\"modesd\",\"sdpl\":%u,\"sdplpath\":\"%s\"}",
                   config.store.lastSdPlaylist, SD_PLAYLISTS_LIST);
        } else {
          sprintf (wsBuf, "{\"playermode\": \"modeweb\"}");
        }
#endif
        break;
      #ifdef USE_SD
        case CHANGEMODE:    config.changeMode(config.newConfigMode); return; break;
      #endif
      default:          break;
    }
    if (strlen(wsBuf) > 0) {
      if (clientId == 0) { websocket.textAll(wsBuf); } else { websocket.text(clientId, wsBuf); }
  #ifdef MQTT_ROOT_TOPIC
      if (clientId == 0 && (request.type == STATION || request.type == ITEM || request.type == TITLE || request.type == MODE)) mqttPublishStatus();
      if (clientId == 0 && request.type == VOLUME) mqttPublishVolume();
  #endif
    }



  }
}

void NetServer::loop() {
  if(network.status==SDREADY) return;
  if (shouldReboot) {
    Serial.println("Rebooting...");
    delay(100);
    ESP.restart();
  }
#if defined(USE_SD) || defined(USE_USB_HOST)
  if (sdReindexPending && !sdReindexRunning) {
    const uint8_t clientId = sdReindexClientId;
    sdReindexRunning = true;
    sdReindexPending = false;
    BaseType_t taskResult;
#if portNUM_PROCESSORS > 1
    const BaseType_t reindexCore =
        CONFIG_ASYNC_TCP_RUNNING_CORE == 0 ? 1 : 0;
    taskResult = xTaskCreatePinnedToCore(
        reindexSDTask, "sdReindex", 8192, &netserver, 1, NULL, reindexCore);
#else
    taskResult = xTaskCreate(reindexSDTask, "sdReindex", 8192, &netserver, 1, NULL);
#endif
    if (taskResult != pdPASS) {
      sdReindexRunning = false;
      if (clientId > 0) {
        websocket.text(clientId, "{\"sderror\":\"reindex\"}");
      } else {
        websocket.textAll("{\"sderror\":\"reindex\"}");
      }
    }
  }
#endif


  if (sdReindexRunning) {
    websocket.cleanupClients();
    return;
  }
  processQueue();
  websocket.cleanupClients();
  switch (importRequest) {
    case IMPL:    importPlaylist();  importRequest = IMDONE; break;
    case IMWIFI:  config.saveWifi(); importRequest = IMDONE; break;
    default:      break;
  }
}

#if IR_PIN!=255
void NetServer::irToWs(const char* protocol, uint64_t irvalue) {
  wsBuf[0]='\0';
  sprintf (wsBuf, "{\"ircode\": %llu, \"protocol\": \"%s\"}", irvalue, protocol);
  websocket.textAll(wsBuf);
}
void NetServer::irValsToWs() {
  if (!irRecordEnable || config.irindex < 0 || config.irindex >= IR_BUTTON_COUNT) return;
  wsBuf[0]='\0';
  snprintf(wsBuf, sizeof(wsBuf),
           "{\"irvals\": [%llu, %llu, %llu], \"iraction\": %u}",
           config.irCode(config.irindex, 0),
           config.irCode(config.irindex, 1),
           config.irCode(config.irindex, 2),
           config.irAction(config.irindex));
  websocket.textAll(wsBuf);
}
#endif

void NetServer::onWsMessage(void *arg, uint8_t *data, size_t len, uint8_t clientId) {
  AwsFrameInfo *info = (AwsFrameInfo*)arg;
  if (info->final && info->index == 0 && info->len == len && info->opcode == WS_TEXT) {
    data[len] = 0;
    if (config.parseWsCommand((const char*)data, _wscmd, _wsval, 65)) {
      if (strcmp(_wscmd, "ping") == 0) {
        websocket.text(clientId, "{\"pong\": 1}");
        return;
      }

      if (strcmp(_wscmd, "usbhost") == 0) {
        const bool enabled = atoi(_wsval) != 0;
        if(enabled == config.store.usbHostMode){
          websocket.text(clientId, "{\"usbhost\":0}");
          return;
        }
        if(config.getMode() == PM_SDCARD && player.isRunning()){
          player.sendCommand({PR_STOP, 0});
        }
        if(sdman.ready){
          sdman.stop();
        }
        config.saveValue(&config.store.usbHostMode, enabled);
        websocket.text(clientId, "{\"usbhost\":1}");
        delay(500);
        esp_restart();
        return;
      }

#ifdef USE_SD
      if (strcmp(_wscmd, "sdplaylist") == 0) {
        if (sdReindexRunning) {
          websocket.text(clientId, "{\"sderror\":\"playlist\"}");
          return;
        }
        char* end = NULL;
        long playlist = strtol(_wsval, &end, 10);
        if (config.getMode() != PM_SDCARD || end == _wsval || *end != '\0' ||
            playlist < 0 || playlist > UINT8_MAX ||
            !config.setSdPlaylist((uint8_t)playlist)) {
          websocket.text(clientId, "{\"sderror\":\"playlist\"}");
          return;
        }
        if (player.isRunning() && config.playlistLength() > 0) {
          player.sendCommand({PR_PLAY, 1});
        }
        if (display.mode() == STATIONS) {
          display.currentPlItem = 1;
          display.resetQueue();
          display.putRequest(DRAWPLAYLIST, 1);
        }
        requestOnChange(GETINDEX, clientId);
        return;
      }
      if (strcmp(_wscmd, "sdreindex") == 0) {
        if (config.getMode() != PM_SDCARD || strcmp(_wsval, "1") != 0) {
          websocket.text(clientId, "{\"sderror\":\"reindex\"}");
          return;
        }
        if (sdReindexPending || sdReindexRunning) {
          websocket.text(clientId, "{\"sderror\":\"reindex\"}");
          return;
        }
        sdReindexClientId = clientId;
        sdReindexPending = true;
        return;
      }
#endif

      // === FIX: обработка команд окна timezone (tzh, tzm, sntp1, sntp2) ===
      if (strcmp(_wscmd, "tzh") == 0) {
        config.saveValue(&config.store.tzHour, (int8_t)atoi(_wsval), false);
        return;
      }
      if (strcmp(_wscmd, "tzm") == 0) {
        config.saveValue(&config.store.tzMin, (int8_t)atoi(_wsval), true);
        return;
      }
      if (strcmp(_wscmd, "sntp1") == 0) {
        config.setSntpOne(_wsval);
        return;
      }
      if (strcmp(_wscmd, "sntp2") == 0) {
        config.setSntpTwo(_wsval);
        return;
      }
      // === /FIX ===

      if (strcmp(_wscmd, "mutebtdelay") == 0) {
        int delay = atoi(_wsval);
        if (delay < 0) delay = 0;
        if (delay > 60) delay = 60;
        config.saveValue(&config.store.muteBtDelay, (uint8_t)delay);
        netserver.requestOnChange(GETSYSTEM, clientId);
        return;
      }

      if (strcmp(_wscmd, "batteryon") == 0) {
        config.saveValue(&config.store.batteryon, (bool)atoi(_wsval), true);
        displayMode_e m = display.mode();
        display.putRequest(NEWMODE, CLEAR);
        display.putRequest(NEWMODE, m);
        return;
      }
      if (strcmp(_wscmd, "voltageon") == 0) {
        config.saveValue(&config.store.voltageon, (bool)atoi(_wsval), true);
        displayMode_e m = display.mode();
        display.putRequest(NEWMODE, CLEAR);
        display.putRequest(NEWMODE, m);
        return;
      }
      if (strcmp(_wscmd, "batoffset") == 0) {
        config.saveValue(&config.store.batoffset, (float)atof(_wsval), true);
        return;
      }

      if (strcmp(_wscmd, "trebble") == 0) {
        int8_t valb = atoi(_wsval);
        config.setTone(config.store.bass, config.store.middle, valb);
        return;
      }
      if (strcmp(_wscmd, "middle") == 0) {
        int8_t valb = atoi(_wsval);
        config.setTone(config.store.bass, valb, config.store.trebble);
        return;
      }
      if (strcmp(_wscmd, "bass") == 0) {
        int8_t valb = atoi(_wsval);
        config.setTone(valb, config.store.middle, config.store.trebble);
        return;
      }
      if (strcmp(_wscmd, "submitplaylistdone") == 0) {
#ifdef MQTT_ROOT_TOPIC
        timekeeper.waitAndDo(5, mqttplaylistSend);
#endif
        if (player.isRunning()) player.sendCommand({PR_PLAY, -config.lastStation()});
        return;
      }

      if (strcmp(_wscmd, "vufadespeed") == 0) {
        config.setVuFadespeed((uint8_t)atoi(_wsval));
        netserver.requestOnChange(GETSYSTEM, clientId);
        return;
      }

      if (strcmp(_wscmd, "screensavervufadespeed") == 0) {
        int fadeSpeed = atoi(_wsval);
        if (fadeSpeed < 1) fadeSpeed = 1;
        if (fadeSpeed > 20) fadeSpeed = 20;
        config.setScreensaverVuFadespeed((uint8_t)fadeSpeed);
        netserver.requestOnChange(GETSYSTEM, clientId);
        return;
      }

            if (strcmp(_wscmd, "screensaver6e5cstyle") == 0) {
        int style = atoi(_wsval);
        if (style < 0) style = 0;
        if (style > 3) style = 3;
        config.setScreensaver6E5CStyle((uint8_t)style);
        netserver.requestOnChange(GETSCREEN, clientId);
        return;
      }
      if (strcmp(_wscmd, "screensavervutype") == 0) {
        int vtype = atoi(_wsval);
        if (vtype < 0) vtype = 0;
        if (vtype > 4) vtype = 0;
        config.setScreensaverVuType((uint8_t)vtype);
        netserver.requestOnChange(GETSCREEN, clientId);
        return;
      }
      if (strcmp(_wscmd, "screensaverstoptype") == 0) {
        int stype = atoi(_wsval);
        if (stype < 0) stype = 0;
        if (stype > 3) stype = 3;
        config.setScreensaverStopType((uint8_t)stype);
        netserver.requestOnChange(GETSCREEN, clientId);
        return;
      }





      if (strcmp(_wscmd, "screensaver6e5ccycle") == 0) {
        int mins = atoi(_wsval);
        if (mins < 1) mins = 1;
        if (mins > 60) mins = 60;
        config.saveValue(&config.store.screensaver6E5CCycleMin, (uint8_t)mins);
        netserver.requestOnChange(GETSCREEN, clientId);
        return;
      }

      if (strcmp(_wscmd, "screensaver6e5ccycle") == 0 || strcmp(_wscmd, "scr6e5ccycle") == 0) {
        int mins = atoi(_wsval);
        if (mins < 1) mins = 1;
        if (mins > 60) mins = 60;
        config.saveValue(&config.store.screensaver6E5CCycleMin, (uint8_t)mins);
        netserver.requestOnChange(GETSCREEN, clientId);
        return;
      }

      if (strcmp(_wscmd, "vuagcpreset") == 0 || strcmp(_wscmd, "vuagc") == 0) {
        int preset = atoi(_wsval);
        if (preset < 1) preset = 1;
        if (preset > 3) preset = 3;
        config.saveValue(&config.store.vuAgcPreset, (uint8_t)preset);
        netserver.requestOnChange(GETSYSTEM, clientId);
        return;
      }

      if (strcmp(_wscmd, "vusensitivity") == 0 || strcmp(_wscmd, "vusens") == 0) {
        int sens = atoi(_wsval);
        if (sens < 50) sens = 50;
        if (sens > 130) sens = 130;
        config.saveValue(&config.store.vuSensitivity, (uint8_t)sens);
        netserver.requestOnChange(GETSYSTEM, clientId);
        return;
      }




      if (strcmp(_wscmd, "faderon") == 0) {
        #if (BRIGHTNESS_PIN != 255)
          config.saveValue(&config.store.faderon, (bool)atoi(_wsval), true);
          updateFaderState();
        #endif
        return;
      }
      if (strcmp(_wscmd, "fadermin") == 0) {
        #if (BRIGHTNESS_PIN != 255)
          config.saveValue(&config.store.fadermin, (uint8_t)atoi(_wsval), true);
          updateFaderState();
        #endif
        return;
      }
      if (strcmp(_wscmd, "fadertimeout") == 0) {
        #if (BRIGHTNESS_PIN != 255)
          config.saveValue(&config.store.fadertimeout, (uint16_t)atoi(_wsval), true);
          updateFaderState();
        #endif
        return;
      }

      if (strcmp(_wscmd, "grndl") == 0) {
        config.saveValue(&config.store.grndlevel, (uint16_t)atoi(_wsval), true);
        Serial.printf("######################### New ground level: %d\n", config.store.grndlevel);
        return;
      }

      if (strcmp(_wscmd, "autoStartTime") == 0) {
        strlcpy(config.store.autoStartTime, _wsval, sizeof(config.store.autoStartTime));
        config.saveValue(config.store.autoStartTime, config.store.autoStartTime,
                         sizeof(config.store.autoStartTime), true, true);
        return;
      }

      if (strcmp(_wscmd, "autoStopTime") == 0) {
        strlcpy(config.store.autoStopTime, _wsval, sizeof(config.store.autoStopTime));
        config.saveValue(config.store.autoStopTime, config.store.autoStopTime,
                         sizeof(config.store.autoStopTime), true, true);
        return;
      }

      if (strcmp(_wscmd, "autoTimerEnabled") == 0) {
        config.saveValue(&config.store.autoTimerEnabled, (bool)atoi(_wsval), true, true);
        return;
      }
      if (strcmp(_wscmd, "autoTimerStation") == 0) {
        config.saveValue(&config.store.autoTimerStation, (uint16_t)atoi(_wsval), true, true);
        return;
      }

      if (strcmp(_wscmd, "autoTimerVolume") == 0) {
        config.saveValue(&config.store.autoTimerVolume, (uint8_t)atoi(_wsval), true, true);
        return;
      }
      if (strcmp(_wscmd, "autoTimerDays") == 0) {
        config.saveValue(&config.store.autoTimerDays, (uint8_t)(atoi(_wsval) & 0x7F), true, true);
        return;
      }
      if (strcmp(_wscmd, "autoTimerStopAlways") == 0) {
        config.saveValue(&config.store.autoTimerStopAlways, (bool)atoi(_wsval), true, true);
        return;
      }
      if (strcmp(_wscmd, "autoTimerSource") == 0) {
        config.setAutoTimerSource((uint8_t)atoi(_wsval));
        return;
      }
      if (strcmp(_wscmd, "autoTimerFadeOutSec") == 0) {
        int duration = atoi(_wsval);
        if (duration < 5) duration = 5;
        if (duration > 3600) duration = 3600;
        config.saveValue(&config.store.autoTimerFadeOutSec, (uint16_t)duration, true, true);
        return;
      }


      // === сброс флагов срабатывания таймера (при Apply) ===
      if (strcmp(_wscmd, "autoTimerLastStart") == 0) {
        config.saveValue(&config.store.autoTimerLastStart, (uint32_t)strtoul(_wsval, NULL, 10), true, true);
        return;
      }
      if (strcmp(_wscmd, "autoTimerLastStop") == 0) {
        config.saveValue(&config.store.autoTimerLastStop, (uint32_t)strtoul(_wsval, NULL, 10), true, true);
        return;
      }

      if (strcmp(_wscmd, "reset") == 0) {
        if (strcmp(_wsval, "timer") == 0) {
          config.saveValue(config.store.autoStartTime, "", sizeof(config.store.autoStartTime), true, true);
          config.saveValue(config.store.autoStopTime,  "", sizeof(config.store.autoStopTime),  true, true);
          config.saveValue(&config.store.autoTimerEnabled,   false,       true, true);
          config.saveValue(&config.store.autoTimerStation,   (uint16_t)0, true, true);
          config.saveValue(&config.store.autoTimerVolume,    (uint8_t)12, true, true);
          config.saveValue(&config.store.autoTimerLastStart, (uint32_t)0, true, true);
          config.saveValue(&config.store.autoTimerLastStop,  (uint32_t)0, true, true);
          config.saveValue(&config.store.autoTimerDays,      (uint8_t)0x7F, true, true);
          config.saveValue(&config.store.autoTimerStopAlways, true, true, true);
          config.saveValue(&config.store.autoTimerFadeOutSec, (uint16_t)10, true, true);
		            config.saveValue(&config.store.autoTimerSource, (uint8_t)0, true, true);

        }
        return;
      }
      if(cmd.exec(_wscmd, _wsval, clientId)){
        return;
      }
    }
  }
}

void NetServer::getPlaylist(uint8_t clientId) {
  sprintf(nsBuf, "{\"file\": \"http://%s%s\"}", config.ipToStr(WiFi.localIP()), PLAYLIST_PATH);
  if (clientId == 0) { websocket.textAll(nsBuf); } else { websocket.text(clientId, nsBuf); }
}

int NetServer::_readPlaylistLine(File &file, char * line, size_t size){
  int bytesRead = file.readBytesUntil('\n', line, size);
  if(bytesRead>0){
    line[bytesRead] = 0;
    if(line[bytesRead-1]=='\r') line[bytesRead-1]=0;
  }
  return bytesRead;
}

bool NetServer::importPlaylist() {
  if(config.getMode()==PM_SDCARD) return false;
  File tempfile = SPIFFS.open(TMP_PATH, "r");
  if (!tempfile) {
    return false;
  }
  char linePl[BUFLEN*3];
  int sOvol;
  _readPlaylistLine(tempfile, linePl, sizeof(linePl)-1);
  if (config.parseCSV(linePl, nsBuf, nsBuf2, sOvol)) {
    tempfile.close();
    SPIFFS.rename(TMP_PATH, PLAYLIST_PATH);
    requestOnChange(PLAYLISTSAVED, 0);
    return true;
  }
  if (config.parseJSON(linePl, nsBuf, nsBuf2, sOvol)) {
    File playlistfile = SPIFFS.open(PLAYLIST_PATH, "w");
    snprintf(linePl, sizeof(linePl)-1, "%s\t%s\t%d", nsBuf, nsBuf2, 0);
    playlistfile.println(linePl);
    while (tempfile.available()) {
      _readPlaylistLine(tempfile, linePl, sizeof(linePl)-1);
      if (config.parseJSON(linePl, nsBuf, nsBuf2, sOvol)) {
        snprintf(linePl, sizeof(linePl)-1, "%s\t%s\t%d", nsBuf, nsBuf2, 0);
        playlistfile.println(linePl);
      }
    }
    playlistfile.flush();
    playlistfile.close();
    tempfile.close();
    SPIFFS.remove(TMP_PATH);
    requestOnChange(PLAYLISTSAVED, 0);
    return true;
  }
  tempfile.close();
  SPIFFS.remove(TMP_PATH);
  return false;
}

void NetServer::requestOnChange(requestType_e request, uint8_t clientId) {
  if(nsQueue==NULL) return;
  nsRequestParams_t nsrequest;
  nsrequest.type = request;
  nsrequest.clientId = clientId;
  xQueueSend(nsQueue, &nsrequest, NSQ_SEND_DELAY);
}

void NetServer::resetQueue(){
  if(nsQueue!=NULL) xQueueReset(nsQueue);
}

void handleUpload(AsyncWebServerRequest *request, String filename, size_t index, uint8_t *data, size_t len, bool final) {
  static int freeSpace = 0;
  if(request->url()=="/upload"){
    if (!index) {
      if(filename!="tempwifi.csv"){
        if(SPIFFS.exists(PLAYLIST_PATH)) SPIFFS.remove(PLAYLIST_PATH);
        if(SPIFFS.exists(INDEX_PATH)) SPIFFS.remove(INDEX_PATH);
        if(SPIFFS.exists(PLAYLIST_SD_PATH)) SPIFFS.remove(PLAYLIST_SD_PATH);
        if(SPIFFS.exists(INDEX_SD_PATH)) SPIFFS.remove(INDEX_SD_PATH);
      }
            size_t total = SPIFFS.totalBytes();
      size_t used  = SPIFFS.usedBytes();
      freeSpace = (total > used + 4096) ? (int)(total - used - 4096) : 0;
      request->_tempFile = SPIFFS.open(TMP_PATH , "w");
    }else{
      
    }
    if (len) {
      if(freeSpace > (int)(index + len)){
        request->_tempFile.write(data, len);
      }
    }

    if (final) {
      request->_tempFile.close();
      freeSpace = 0;
    }
  }else if(request->url()=="/update"){
    if (!index) {
      int target = (request->getParam("updatetarget", true)->value() == "spiffs") ? U_SPIFFS : U_FLASH;
      Serial.printf("Update Start: %s\n", filename.c_str());
      player.sendCommand({PR_STOP, 0});
      display.putRequest(NEWMODE, UPDATING);
      if (!Update.begin(UPDATE_SIZE_UNKNOWN, target)) {
        Update.printError(Serial);
        request->send(200, "text/html", updateError());
      }
    }
    if (!Update.hasError()) {
      if (Update.write(data, len) != len) {
        Update.printError(Serial);
        request->send(200, "text/html", updateError());
      }
    }
    if (final) {
      if (Update.end(true)) {
        Serial.printf("Update Success: %uB\n", index + len);
      } else {
        Update.printError(Serial);
        request->send(200, "text/html", updateError());
      }
    }
  }else{
    DBGVB("File: %s, size:%u bytes, index: %u, final: %s\n", filename.c_str(), len, index, final?"true":"false");
    if (!index) {
      player.sendCommand({PR_STOP, 0});
      String spath = "/www/";
      if(filename=="playlist.csv" || filename=="wifi.csv") spath = "/data/";
      request->_tempFile = SPIFFS.open(spath + filename , "w");
    }
    if (len) {
      request->_tempFile.write(data, len);
    }
    if (final) {
      request->_tempFile.close();
      if(filename=="playlist.csv") config.indexPlaylist();
    }
  }
}

void onWsEvent(AsyncWebSocket *server, AsyncWebSocketClient *client, AwsEventType type, void *arg, uint8_t *data, size_t len) {
  switch (type) {
    case WS_EVT_CONNECT:
      if (config.store.audioinfo) Serial.printf("[WEBSOCKET] client #%lu connected from %s\n", client->id(), config.ipToStr(client->remoteIP()));


#if IR_PIN!=255
      {
        char features[96];
        snprintf(features, sizeof(features),
                 "{\"irfeatures\":{\"sd\":%s,\"power\":%s,\"bt\":%s}}",
                 SDC_CS != 255 ? "true" : "false",
                 POWER_PIN != 255 ? "true" : "false",
                 (BLUETOOTH_ENABLED) ? "true" : "false");
        client->text(features);
      }
#endif

      break;
    case WS_EVT_DISCONNECT: if (config.store.audioinfo) Serial.printf("[WEBSOCKET] client #%lu disconnected\n", client->id()); break;
    case WS_EVT_DATA: netserver.onWsMessage(arg, data, len, client->id()); break;
    case WS_EVT_PONG:
    case WS_EVT_ERROR:
      break;
  }
}
void handleNotFound(AsyncWebServerRequest * request) {
#if defined(HTTP_USER) && defined(HTTP_PASS)
  if(network.status == CONNECTED)
    if (request->url() == "/logout") {
      request->send(401);
      return;
    }
    if (!request->authenticate(HTTP_USER, HTTP_PASS)) {
      return request->requestAuthentication();
    }
#endif
  if(request->url()=="/emergency") { request->send_P(200, "text/html", emergency_form); return; }
  if(request->method() == HTTP_POST && request->url()=="/webboard" && config.emptyFS) { request->redirect("/"); ESP.restart(); return; }
  if (request->method() == HTTP_GET) {
    DBGVB("[%s] client ip=%s request of %s", __func__, config.ipToStr(request->client()->remoteIP()), request->url().c_str());
    if (strcmp(request->url().c_str(), PLAYLIST_PATH) == 0 || 
        strcmp(request->url().c_str(), SSIDS_PATH) == 0 || 
        strcmp(request->url().c_str(), INDEX_PATH) == 0 || 
        strcmp(request->url().c_str(), TMP_PATH) == 0 || 
        strcmp(request->url().c_str(), PLAYLIST_SD_PATH) == 0 || 
        strcmp(request->url().c_str(), INDEX_SD_PATH) == 0) {
#ifdef MQTT_ROOT_TOPIC
      if (strcmp(request->url().c_str(), PLAYLIST_PATH) == 0) while (mqttplaylistblock) vTaskDelay(5);
#endif
      if(strcmp(request->url().c_str(), PLAYLIST_PATH) == 0 && config.getMode()==PM_SDCARD){
        if (netserver.sdReindexRunning) {
          request->send(503, "text/plain", "SD playlists are being reindexed");
          return;
        }
        netserver.chunkedHtmlPage("application/octet-stream", request, config.sdPlaylistTrackPath());
      }else{
        netserver.chunkedHtmlPage("application/octet-stream", request, request->url().c_str());
      }
      return;
    }
#ifdef USE_SD
    if (config.getMode() == PM_SDCARD &&
        strcmp(request->url().c_str(), SD_PLAYLISTS_LIST) == 0) {
      if (netserver.sdReindexRunning) {
        request->send(503, "text/plain", "SD playlists are being reindexed");
        return;
      }
      netserver.chunkedHtmlPage("text/csv; charset=utf-8", request, SD_PLAYLISTS_LIST);
      return;
    }
#endif
  }
  
  if (request->method() == HTTP_POST) {
    if(request->url()=="/webboard"){ request->redirect("/"); return; }
    if(request->url()=="/upload"){
      if (request->hasParam("plfile", true, true)) {
        netserver.importRequest = IMPL;
        request->send(200);
      } else if (request->hasParam("wifile", true, true)) {
        netserver.importRequest = IMWIFI;
        request->send(200);
      } else {
        request->send(404);
      }
      return;
    }
    if(request->url()=="/update"){
      shouldReboot = !Update.hasError();
      AsyncWebServerResponse *response = request->beginResponse(200, "text/plain", shouldReboot ? "OK" : updateError());
      response->addHeader("Connection", "close");
      request->send(response);
      return;
    }
  }
  
  if (request->url() == "/favicon.ico") {
    request->send(200, "image/x-icon", "data:,");
    return;
  }
  if (request->url() == "/variables.js") {
    sprintf (netserver.nsBuf, "var yoVersion='%s';\nvar formAction='%s';\nvar playMode='%s';\nvar bluetoothEnabled=%s;\n", YOVERSION, (network.status == CONNECTED && !config.emptyFS)?"webboard":"", (network.status == CONNECTED)?"player":"ap",
#if defined(BLUETOOTH_ENABLED) && BLUETOOTH_ENABLED
             "true"
#else
             "false"
#endif
    );
    request->send(200, "text/html", netserver.nsBuf);
    return;
  }
    if (strcmp(request->url().c_str(), "/settings.html") == 0 || strcmp(request->url().c_str(), "/update.html") == 0 || strcmp(request->url().c_str(), "/ir.html") == 0){
#if defined(USE_SD) || defined(USE_USB_HOST)
    exitFileExplorerMode();
#endif
    AsyncWebServerResponse *response = request->beginResponse_P(200, "text/html", index_html);
    response->addHeader("Cache-Control","max-age=31536000");
    request->send(response);
    return;
  }

  if (request->method() == HTTP_GET && request->url() == "/webboard") {
    request->send_P(200, "text/html", emptyfs_html);
    return;
  }
  Serial.print("Not Found: ");
  Serial.println(request->url());
  request->send(404, "text/plain", "Not found");
}

void handleIndex(AsyncWebServerRequest * request) {
  if(config.emptyFS){
    if(request->url()=="/" && request->method() == HTTP_GET ) { request->send_P(200, "text/html", emptyfs_html); return; }
    if(request->url()=="/" && request->method() == HTTP_POST) {
      if(request->arg("ssid")!="" && request->arg("pass")!=""){
        netserver.nsBuf[0]='\0';
        snprintf(netserver.nsBuf, sizeof(netserver.nsBuf), "%s\t%s", request->arg("ssid").c_str(), request->arg("pass").c_str());
        request->redirect("/");
        config.saveWifiFromNextion(netserver.nsBuf);
        return;
      }
      request->redirect("/"); 
      ESP.restart();
      return;
    }
    Serial.print("Not Found: ");
    Serial.println(request->url());
    request->send(404, "text/plain", "Not found");
    return;
  }
#if defined(HTTP_USER) && defined(HTTP_PASS)
  if(network.status == CONNECTED)
    if (!request->authenticate(HTTP_USER, HTTP_PASS)) {
      return request->requestAuthentication();
    }
#endif
  if (strcmp(request->url().c_str(), "/") == 0 && request->params() == 0) {
#if defined(USE_SD) || defined(USE_USB_HOST)
    exitFileExplorerMode();
#endif
    if(network.status == CONNECTED) {
      AsyncWebServerResponse *response = request->beginResponse_P(200, "text/html", index_html);
      response->addHeader("Cache-Control","max-age=31536000");
      request->send(response);
    } else request->redirect("/settings.html");
    return;
  }
  if(network.status == CONNECTED){
    int paramsNr = request->params();
    if(paramsNr==1){
      AsyncWebParameter* p = request->getParam(0);
      if(cmd.exec(p->name().c_str(),p->value().c_str())) {
        if(p->name()=="reset" || p->name()=="clearspiffs") request->redirect("/");
        if(p->name()=="clearspiffs") { delay(100); ESP.restart(); }
        request->send(200, "text/plain", "");
        return;
      }
    }
    if (request->hasArg("trebble") && request->hasArg("middle") && request->hasArg("bass")) {
      config.setTone(request->getParam("bass")->value().toInt(), request->getParam("middle")->value().toInt(), request->getParam("trebble")->value().toInt());
      request->send(200, "text/plain", "");
      return;
    }
    if (request->hasArg("sleep")) {
      int sford = request->getParam("sleep")->value().toInt();
      int safterd = request->hasArg("after")?request->getParam("after")->value().toInt():0;
      if(sford > 0 && safterd >= 0){ request->send(200, "text/plain", ""); config.sleepForAfter(sford, safterd); return; }
    }
    request->send(404, "text/plain", "Not found");
    
  }else{
    request->send(404, "text/plain", "Not found");
  }
}