// One file per tab: importing them registers them with App.register(). The groups
// (Dispositivo, Robot, Media, Sistema) become the separators of the rail. Info is first:
// it is the default landing tab.
//
// Some tabs are "sub-tabs" (hidden): they keep their own page but are shown inside a
// host with a segmented control, so the rail stays short — Media = MP3 + Audio,
// Chat = Chat + Assistente. The hosts are created at the end, then the rail order is
// fixed explicitly.

import App from '../app.js';

import './info.js';
import './settings.js';
import './stats.js';

import './brain.js';
import './radar.js';
import './assistant.js';  // sub-tab (hidden): inside Chat
import './chat.js';       // sub-tab (hidden): inside Chat
import './control.js';

import './mp3.js';        // sub-tab (hidden): inside Media
import './gbc.js';       // sub-tab (hidden): inside Media
import './tools.js';      // sub-tab (hidden): inside Media
import './news.js';
import './streams.js';    // sub-tab (hidden): inside Streaming
import './live.js';       // sub-tab (hidden): inside Streaming

import './notify.js';
import './files.js';
import './conn.js';       // sub-tab (hidden): inside Impostazioni
import './about.js';
import './api.js';

// The hosts (visible in the rail, with sub-tabs inside).
App.host('media', 'Media', 'mp3', 'Media', 'Musica, clip audio e il Game Boy del robot', ['mp3', 'gbc', 'tools']);
App.host('convo', 'Conversazione', 'chat', 'Robot', 'Chat, assistente, notifiche e iterazioni', ['chat', 'assistant', 'notify']);
App.host('streaming', 'Streaming', 'streams', 'Media', 'Telecamere, video live e controllo remoto', ['streams', 'live', 'control']);

// A clean rail order, independent of the import order above.
const ORDER = ['info', 'settings', 'stats', 'brain', 'radar', 'convo', 'media',
  'news', 'streaming', 'files', 'about', 'api'];
App.tabs.sort((a, b) => {
  const ia = ORDER.indexOf(a.id), ib = ORDER.indexOf(b.id);
  return (ia < 0 ? 999 : ia) - (ib < 0 ? 999 : ib);
});