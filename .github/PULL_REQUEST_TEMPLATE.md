<!--
  Pull request template / Modello di pull request.
-->

## What / Cosa

<!-- 1–2 frasi su cosa cambia e perché. / Brief summary of changes and why. -->

## Type / Tipo

- [ ] Bug fix
- [ ] New feature / Nuova funzionalità
- [ ] Documentation or Website / Documentazione o Sito
- [ ] Build, CI, or Packaging / Build, CI o Packaging
- [ ] Refactoring

## Checklist / Controlli

- [ ] Firmware compila senza errori (`pio run -e sparky_amoled`) / Firmware builds cleanly
- [ ] Asset Web e test offline passano (`node tests/test_web_assets.mjs`, `py tests/test_repo_consistency.py`)
- [ ] Controllo sito positivo (`py tools/check_site.py --config site.config.json`)
- [ ] Lingua IT/EN aggiornata su vetro (`I18n.h` / `lang/*`) e Web (`i18n.js`, `site/assets/i18n.js`)
- [ ] Nessun segreto, `secrets.h`, IP privato locale, password o ROM nel diff
- [ ] Documentazione aggiornata (`README*.md`, `docs/`, `CHANGELOG.md`)
