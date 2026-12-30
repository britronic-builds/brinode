// Built-in pages. They are part of the firmware, so they work without the web interface
// in the file system. Plain HTML, no build step, no external files.
#pragma once

namespace lpu {

constexpr char kDiagPage[] = R"html(<!doctype html>
<html lang="en">
<meta charset="utf-8">
<meta name="viewport" content="width=device-width">
<title>BriNode diagnostics</title>
<style>
body { font-family: sans-serif; margin: 1em; color: #1f2933; background: #f4f6f8 }
td { padding: .15em 1em .15em 0 }
pre { background: #fff; border: 1px solid #cbd2d9; padding: .5em; white-space: pre-wrap }
#log { height: 50vh; overflow-y: auto }
.E { color: #c62828 } .W { color: #a04500 } .D { color: #52606d }
</style>
<h1>BriNode diagnostics</h1>
<p><a href="/update">Install an update</a></p>
<table id="info"></table>
<h2>Log <small id="state"></small></h2>
<pre id="log"></pre>
<h2>Self-test</h2>
<p><button id="copy">Select report</button></p>
<pre id="report"></pre>
<script>
const byId = id => document.getElementById(id);
const kB = n => Math.round(n / 1024) + ' kB';
const show = {
  version: i => i.version + ' (' + i.commit + ', ' + i.env + ')',
  board: i => i.board,
  name: i => i.name,
  uptime: i => new Date(i.uptimeMs).toISOString().slice(11, 19) +
    (i.uptimeMs >= 864e5 ? ' + ' + Math.floor(i.uptimeMs / 864e5) + ' d' : ''),
  'last reset': i => i.resetReason,
  'app slot': i => i.partition + ', last update: ' + i.lastUpdate,
  'free heap': i => kB(i.heapFree) + ' (minimum ' + kB(i.heapMinimum) + ', largest block ' +
    kB(i.heapLargestBlock) + ')',
  'free PSRAM': i => kB(i.psramFree),
  'Wi-Fi': i => i.wifiMode + ' ' + i.ssid + ' ' + i.ip +
    (i.wifiMode === 'client' ? ' (' + i.rssi + ' dBm)' : ''),
  'access point': i => i.bssid ? i.bssid + ', channel ' + i.channel : '',
  'web interface': i => i.webFiles ? 'installed' : 'not installed',
};
async function refresh() {
  try {
    const info = await (await fetch('/api/info')).json();
    byId('info').replaceChildren(...Object.keys(show).map(key => {
      const row = document.createElement('tr');
      row.insertCell().textContent = key;
      row.insertCell().textContent = show[key](info);
      return row;
    }));
    const report = await (await fetch('/api/selftest')).text();
    if (byId('report').textContent !== report) byId('report').textContent = report;
  } catch (e) { /* restarting; the next round shows the new state */ }
  setTimeout(refresh, 2000);
}
function connect() {
  const socket = new WebSocket('ws://' + location.host + '/ws/log');
  const log = byId('log');
  socket.onopen = () => { log.textContent = ''; byId('state').textContent = 'live'; };
  socket.onmessage = event => {
    const follow = log.scrollTop + log.clientHeight >= log.scrollHeight - 4;
    const line = document.createElement('div');
    line.textContent = event.data;
    line.className = (/^\[[^\]]*\] ([EWID]) /.exec(event.data) || [])[1] || '';
    log.append(line);
    while (log.childElementCount > 2000) log.firstChild.remove();
    if (follow) log.scrollTop = log.scrollHeight;
  };
  socket.onclose = () => { byId('state').textContent = 'disconnected'; setTimeout(connect, 2000); };
}
byId('copy').onclick = () => getSelection().selectAllChildren(byId('report'));
refresh();
connect();
</script>
)html";

constexpr char kUpdatePage[] = R"html(<!doctype html>
<html lang="en">
<meta charset="utf-8">
<meta name="viewport" content="width=device-width">
<title>BriNode update</title>
<style>
body { font-family: sans-serif; margin: 1em; color: #1f2933; background: #f4f6f8 }
progress { width: 100% }
</style>
<h1>BriNode update</h1>
<p>Firmware (<code>firmware-….bin</code>) or file system (<code>littlefs-….bin</code>); the
device recognizes which one it is. A file system image replaces everything stored in the
file system.</p>
<form>
<p><input type="file" name="image" accept=".bin" required></p>
<p><button>Install</button></p>
</form>
<p><progress max="100" value="0" hidden></progress></p>
<p id="result"></p>
<p><a href="/diag">Diagnostics</a></p>
<script>
const form = document.querySelector('form');
const bar = document.querySelector('progress');
const result = document.getElementById('result');
form.onsubmit = event => {
  event.preventDefault();
  const request = new XMLHttpRequest();
  const button = form.querySelector('button');
  const done = text => { result.textContent = text; button.disabled = false; };
  request.open('POST', '/update');
  request.upload.onprogress = e => { bar.value = e.loaded / e.total * 100; };
  request.onload = () => done(request.status + ': ' + (request.responseText || request.statusText));
  request.onerror = () => done('connection lost');
  request.send(new FormData(form));
  button.disabled = true;
  bar.hidden = false;
  result.textContent = '';
};
</script>
)html";

}  // namespace lpu
