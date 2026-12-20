# GrainForge 3.1.4 - Bugfix-Update

Reine Fehlerkorrekturen auf Basis von 3.1.3 (OTT Pro). Keine Parameter-IDs geaendert; Projekte und Presets
aus 3.1.3 bleiben kompatibel.

## Behobene Fehler

### Audio / DSP
- **Autochop "Transient":** Der Transienten-Detektor verglich die Fensterspitze nur mit einem einzelnen Sample
  und setzte dadurch bei lauten oder gehaltenen Signalen etwa alle 60 ms einen falschen Marker
  (Test: 4 Drum-Hits ergaben 20 Marker, ein gehaltener Ton 66). Jetzt wird die Spitze mit dem Mittel der
  vorangehenden ~40 ms verglichen und beide Stereokanaele werden ausgewertet (Test: exakt 4 bzw. 2 Marker).
- **OTT Time:** Der Regler hatte einen Skew von 0.01 und war praktisch nicht bedienbar (fast der gesamte Weg
  lag am oberen Ende). Skew jetzt 0.4307, d. h. 1.0x liegt in der Reglermitte.
- **Filter ausschalten:** Beim Abschalten wurde das Filter hart abgeschnitten (Knacken). Es wird jetzt wie
  alle anderen Effekte ueber ~10 ms ausgeblendet.
- **Foley-Wiedergabe:** Die Schleifen-Rueckfuehrung nutzte eine `while`-Schleife, die nach dem Laden eines
  kuerzeren Foley-Samples sehr viele Durchlaeufe im Audio-Thread brauchen konnte. Jetzt `fmod`.
- **Audio-Thread:** Ein `static` AudioBuffer wurde beim ersten Block im Audio-Thread allokiert; entfernt.
  Sample-Lesefunktion prueft die Position jetzt vor dem `int`-Cast (NaN/Ueberlauf-sicher).

### Zustand / Dateien
- **Fehlende Sample-Datei:** Wurde ein Projekt geoeffnet, dessen Sample nicht mehr existiert (verschoben,
  externes Laufwerk), ging der Pfad beim naechsten Speichern verloren. Der Pfad bleibt jetzt erhalten.
- **Redundantes Neuladen:** Hosts, die `setStateInformation` mehrfach aufrufen (z. B. Undo), luden dasselbe
  Sample jedes Mal neu. Jetzt wird nur geladen, wenn sich die Datei geaendert hat.
- **Sehr grosse/defekte Audiodateien:** Ausnahmen beim Laden (z. B. Speichermangel) werden abgefangen und
  fuehren nicht mehr zum Absturz des Hosts.
- **Initial Preset:** Parameter werden mit Change-Gesten zurueckgesetzt (sauberer fuer Host-Automation).

### Oberflaeche
- **Versteckte aktive Effekte:** Nach "Load Preset" oder "Initial Preset" blieben Effekt-Panels
  unsichtbar, obwohl der Effekt aktiv war (und umgekehrt). Die Panels folgen jetzt den "On"-Parametern,
  auch bei Host-Automation.
- **Versteckte LFOs 7-12:** Aktive LFOs aus einem Projekt/Preset waren unsichtbar, solange sie nicht
  manuell eingeblendet wurden. Sie werden jetzt automatisch eingeblendet.
- **OTT-Presets:** Stand "Comp Release" auf Tempo-Sync, wurde der Preset-Wert ignoriert. Der Sync-Modus wird
  jetzt auf "Free" gestellt.
- **Fehlermeldungen:** Fehlgeschlagenes Laden von Samples/Presets und Speichern von Presets wurde bisher
  stillschweigend ignoriert; jetzt erscheint eine Meldung.
- Versionsanzeige im Kopf zeigte "v3.0"; zeigt jetzt die echte Plugin-Version.
- Destruktor von `ParamSlider`: Listener werden vor `cancelPendingUpdate()` entfernt (Race beim Schliessen).
- OTT-Meter zeichnet nur noch, wenn sichtbar.

### Build / CI
- GitHub-Workflow laeuft auch fuer `master`; der fehleranfaellige `_deps`-Cache wurde entfernt;
  zusaetzliche Pruefung, dass die eigentliche VST3-Binaerdatei im Bundle liegt.
- `build_windows.bat` reicht Zusatzargumente (z. B. `-DJUCE_DIR=...`) an CMake durch.
- CMake: Standard-Build-Typ Release fuer Einzel-Konfigurations-Generatoren.
- `.gitignore`: `_deps/` ergaenzt.
- Lokale Variable `spec` in `prepareToPlay` verdeckte das Member `spec` (Warnung C4458); umbenannt.
