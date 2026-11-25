// Minimal i18n for the site: data-i18n="key" nodes are replaced with the current
// language. The toggle persists in localStorage. Shared by index.html and tech.html.
const DICT = {
  it: {
    "nav.screenshots": "Screenshot",
    "nav.device": "Device",
    "nav.web": "Webpage",
    "nav.emu": "Emulatore",
    "nav.tech": "Tecnico",
    "nav.repo": "Repo",
    "hero.badge.mcu": "MCU",
    "hero.badge.disp": "Display",
    "hero.badge.lic": "Licenza",
    "hero.badge.cloud": "Web",
    "hero.cta.device": "Apri il robot",
    "hero.cta.tech": "Come funziona",
    "hero.cta.emu": "Emulatore",
    "screenshots.title": "Screenshot",
    "screenshots.sub": "Tre aree: il dispositivo, l'interfaccia web e l'emulatore. Dati sensibili (IP, SSID, MAC) mascherati.",
    "area.device": "Device — il viso e le animazioni",
    "area.web": "Webpage — ogni tab e sottotab",
    "area.emu": "Emulatore — WIP",
    "features.title": "Funzioni",
    "features.sub": "Tutto gira sul dispositivo: il firmware è il prodotto, la pagina web è un telecomando.",
    "manual.title": "Manuale d'uso",
    "flows.title": "Schemi e flussi",
    "repo.title": "Repository & licenza",
    "emu.title": "Emulatore (incompleto)",
    "emu.note": "L'emulatore Windows (robot_emu.exe) riproduce il viso e gli atti sul display 368×448. È ancora da completare (non tutte le app del dispositivo sono emulate).",
    "emu.run": "Avvia l'emulatore",
    "tech.title": "Come funziona",
    "tech.sub": "Architettura, logica, Brain, gestione assistenti e flussi.",
    "footer.right": "Sito di progetto",
    "stats.title": "Numeri del progetto",
    "stats.sub": "Statistiche nerd del repository (contatori animati).",
    "project.title": "Il progetto"
  },
  en: {
    "nav.screenshots": "Screenshots",
    "nav.device": "Device",
    "nav.web": "Webpage",
    "nav.emu": "Emulator",
    "nav.tech": "Technical",
    "nav.repo": "Repo",
    "hero.badge.mcu": "MCU",
    "hero.badge.disp": "Display",
    "hero.badge.lic": "License",
    "hero.badge.cloud": "Web",
    "hero.cta.device": "Open the robot",
    "hero.cta.tech": "How it works",
    "hero.cta.emu": "Emulator",
    "screenshots.title": "Screenshots",
    "screenshots.sub": "Three areas: the device, the web interface and the emulator. Sensitive data (IP, SSID, MAC) is masked.",
    "area.device": "Device — the face and animations",
    "area.web": "Webpage — every tab and sub-tab",
    "area.emu": "Emulator — WIP",
    "features.title": "Features",
    "features.sub": "Everything runs on the device: the firmware is the product, the web page is a remote control.",
    "manual.title": "Manual",
    "flows.title": "Schemas and flows",
    "repo.title": "Repository & license",
    "emu.title": "Emulator (incomplete)",
    "emu.note": "The Windows emulator (robot_emu.exe) reproduces the face and acts on the 368×448 display. It is still a work in progress (not every device app is emulated).",
    "emu.run": "Launch the emulator",
    "tech.title": "How it works",
    "tech.sub": "Architecture, logic, Brain, assistant management and flows.",
    "footer.right": "Project site",
    "stats.title": "Project numbers",
    "stats.sub": "Nerd stats of the repository (animated counters).",
    "project.title": "The project"
  }
};
let LANG = localStorage.getItem("lang") || (navigator.language || "it").slice(0, 2);
if (!DICT[LANG]) LANG = "it";
function applyLang() {
  document.documentElement.lang = LANG;
  document.querySelectorAll("[data-i18n]").forEach((el) => {
    const v = DICT[LANG][el.dataset.i18n];
    if (v != null) el.innerHTML = v;
  });
  const b = document.getElementById("langBtn");
  if (b) b.textContent = LANG === "it" ? "EN" : "IT";
}
document.addEventListener("DOMContentLoaded", () => {
  applyLang();
  const b = document.getElementById("langBtn");
  if (b) b.addEventListener("click", () => {
    LANG = LANG === "it" ? "en" : "it";
    localStorage.setItem("lang", LANG);
    applyLang();
  });
});