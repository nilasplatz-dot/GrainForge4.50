# GrainForge als VST3 bauen (GitHub Actions)

## Einmalig: Repository anlegen
1. Auf github.com einloggen -> oben rechts "+" -> "New repository".
2. Name z. B. `GrainForge`, "Private" ist okay, KEIN README/.gitignore hinzufuegen -> "Create repository".
3. Dieses ZIP auf dem PC entpacken. Wichtig: der Inhalt des Ordners muss direkt im Repository liegen
   (also `CMakeLists.txt`, `Source/` und der versteckte Ordner `.github/` auf oberster Ebene).
4. Auf der leeren Repo-Seite "uploading an existing file" anklicken und ALLE Dateien und Ordner
   (auch `.github`) per Drag & Drop hineinziehen. Falls `.github` nicht sichtbar ist:
   im Explorer "Ansicht -> Anzeigen -> Ausgeblendete Elemente" einschalten.
5. Unten "Commit changes" klicken.

## Bauen
1. Im Repository oben auf den Tab **Actions** gehen.
2. Links "Build GrainForge 3.1.4 VST3 (Windows)" waehlen. Der Build startet nach dem Upload automatisch,
   sonst "Run workflow" klicken.
3. Warten (erster Lauf ca. 10-20 Minuten, JUCE wird heruntergeladen).
4. Gruener Haken = fertig. Den Lauf anklicken, unten bei **Artifacts** `GrainForge-3.1.4-VST3-Windows` herunterladen.

## Installieren
1. Das heruntergeladene ZIP entpacken. Darin liegt der Ordner `GrainForge.vst3`.
2. Den GANZEN Ordner nach `C:\Program Files\Common Files\VST3\` kopieren (Administratorrechte bestaetigen).
3. FL Studio: Options -> Manage plugins -> "Find installed plugins" (mit Verify) -> GrainForge in der Liste.
   Als Instrument ueber "Add" -> Plugin laden.

## Wenn der Build rot ist
Auf den roten Lauf klicken, den fehlgeschlagenen Schritt aufklappen und die Fehlermeldung
(die Zeilen mit `error`) kopieren und weitergeben.
