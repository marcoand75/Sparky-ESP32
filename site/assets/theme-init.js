// Sincrono nel <head>: evita il lampo del tema sbagliato. Deve restare minimo.
// (Allegato A3 dello standard 2.0.0, prefisso progetto "sparky_")
(function () {
  var root = document.documentElement;
  var saved = null;
  try { saved = localStorage.getItem('sparky_theme'); } catch (e) {}
  if (saved !== 'dark' && saved !== 'light') {
    saved = matchMedia('(prefers-color-scheme: light)').matches ? 'light' : 'dark';
  }
  root.dataset.theme = saved;
  root.classList.add('js');
})();
