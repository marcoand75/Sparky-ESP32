// The remote tele-assistance: the live MJPEG stream (the glass becomes the camera) and
// the PCM audio channel. Moved here from Connettività so that everything about streaming
// (saved cameras + live) lives together in the Streaming host.

import App, { icon, esc } from '../app.js';

export default App.register({
  id: 'live',
  hidden: true,  // shown inside the Streaming host
  label: 'Video Live',
  icon: 'streams',
  group: 'Media',
  hint: 'Video live MJPEG e audio PCM dal robot',

  render() {
    return `
    <div class="grid">
      <section class="panel span-2">
        <div class="panel-h"><span class="h-icon">${icon('streams')}</span><h2>Video Live</h2>
          <span class="h-actions"><button class="sm" id="btnStreamRefresh">Aggiorna</button></span>
        </div>
        <div class="panel-b">
          <div class="kpis" id="streamInfo" style="margin-bottom:12px"></div>
          <div class="rows">
            <div class="row stack">
              <span class="r-label">URL video <small>MJPEG, il vetro diventa lo stream</small></span>
              <div class="barRow">
                <input id="streamUrl" type="text" placeholder="http://192.168.100.68:8080/">
                <button class="primary" id="btnStreamOpen">Apri</button>
                <button class="danger" id="btnStreamClose">Chiudi</button>
              </div>
            </div>
            <div class="row stack">
              <span class="r-label">URL audio <small>PCM 16 kHz mono, vuoto = in attesa</small></span>
              <div class="barRow">
                <input id="audioUrl" type="text" placeholder="http://192.168.100.68:8080/pcm">
                <button id="btnAudioOn">Audio on</button>
                <button class="ghost" id="btnAudioOff">Audio off</button>
              </div>
            </div>
          </div>
          <p class="small muted" style="margin-top:10px">
            <code>ffmpeg -i in.mp4 -f mpjpeg -q:v 6 -r 10 http://&lt;device&gt;:8080/mjpe</code> ·
            audio: <code>ffmpeg -i in.mp4 -f s16le -ar 16000 -ac 1 http://&lt;device&gt;:8081/pcm</code>
          </p>
        </div>
      </section>
    </div>`;
  },

  async mount(root) {
    const $id = (id) => root.querySelector('#' + id);

    const streamLoad = async () => {
      let d = null;
      try { d = await App.get('/api/stream'); } catch (e) { return; }
      const el = $id('streamInfo');
      if (!el) return;
      el.innerHTML = `
        <div class="kpi"><span>Stato</span><b style="font-size:13px">${esc(d.state || '-')}</b></div>
        <div class="kpi"><span>FPS</span><b style="font-size:13px">${d.fps || 0}</b></div>
        <div class="kpi"><span>Risoluzione</span><b style="font-size:13px">${d.w || 0}x${d.h || 0}</b></div>
        <div class="kpi"><span>Frame</span><b style="font-size:13px">${d.frames || 0}</b></div>
        <div class="kpi"><span>MB</span><b style="font-size:13px">${((d.bytes || 0) / 1048576).toFixed(1)}</b></div>
        <div class="kpi"><span>Audio</span><b style="font-size:13px">${d.audio ? 'on' : 'off'}</b></div>`;
    };

    $id('btnStreamRefresh').addEventListener('click', streamLoad);
    $id('btnStreamOpen').addEventListener('click', async () => {
      const u = $id('streamUrl').value;
      if (!u) return;
      const r = await App.post('/api/stream/open', { url: u });
      if (!r.ok) App.toast('Stream: ' + (r.error || 'errore'), 'err');
      streamLoad();
    });
    $id('btnStreamClose').addEventListener('click', async () => {
      await App.post('/api/stream/close');
      streamLoad();
    });
    $id('btnAudioOn').addEventListener('click', async () => {
      await App.post('/api/stream/audio', { url: $id('audioUrl').value });
      streamLoad();
    });
    $id('btnAudioOff').addEventListener('click', async () => {
      await App.post('/api/stream/audio', { url: '-' });
      streamLoad();
    });

    streamLoad();
  },
});