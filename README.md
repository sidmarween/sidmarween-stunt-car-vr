# Stunt Car Racer VR (Meta Quest)

VR-Mod von **Stunt Car Racer** (Geoff Crammond, 1989) für die **Meta Quest 2 / 3 / 3S / Pro** – nativ als Quest-App (Android, OpenXR, OpenGL ES 3).

Grundlage ist der Open-Source-Nachbau [Stunt Car Remake](https://github.com/ptitSeb/stuntcarremake) (Linux-Port von ptitSeb, ursprünglich [stuntcarremake auf SourceForge](http://sourceforge.net/projects/stuntcarremake/)). Physik, Gegner, Strecken und Sounds kommen unverändert aus dem Remake, es wird keine Amiga-Diskette gebraucht.

## Was ist neu in VR

- **Fahrersitz in 3D:** Du sitzt im Auto und kannst dich frei umsehen, Strecke, Gegner, Himmel, Boden und die Berge am Horizont sind echte 3D-Objekte.
- **3D-Cockpit:** Überrollbügel, Armaturenbrett, Lenkrad, das sich mit dem Stick dreht, die verchromten V8-Ansaugrohre auf der Motorhaube und federnde, drehende Vorderräder. Auf dem Armaturenbrett ein Display mit **Geschwindigkeit in km/h**, Runde, Boost, Abstand zum Gegner und Schaden.
- **Greifbares Lenkrad:** Deine Hände sind im Auto zu sehen. Fass das Lenkrad mit den Grip-Tasten an (es leuchtet auf, wenn du nah genug bist, beim Zugreifen vibriert der Controller) und dreh es – mit einer oder beiden Händen. Loslassen: es stellt sich von selbst gerade.
- **Analoge Pedale:** Der rechte Trigger gibt je nach Druck mehr oder weniger Gas, beim Loslassen rollt das Auto aus. Der linke Trigger bremst kräftig (und setzt im Stand langsam zurück).
- Das **Original-2D-Cockpit** gibt es weiterhin (Klick auf den rechten Stick).
- **Flüssig statt ruckelig:** Das Original bewegt die Welt nur ~8× pro Sekunde. In VR werden Kamera und Gegner zwischen den Physik-Schritten interpoliert und laufen mit 72–120 Hz.
- **Menü als Kino:** Das Original-Menü läuft auf einer großen virtuellen Leinwand, darunter dreht sich ein Miniaturmodell der gewählten Strecke.
- **Vibration** bei Schäden.

## Installation

1. Entwicklermodus der Quest aktivieren (Meta-Horizon-App → Gerät → Entwicklermodus).
2. Unter [Releases](../../releases) die neueste `StuntCarVR.apk` herunterladen.
3. Mit **SideQuest** installieren oder per `adb install -r StuntCarVR.apk`.
4. In der Quest: Bibliothek → **Unbekannte Quellen** → *Stunt Car Racer VR*.

## Steuerung (Touch-Controller)

| Wo | Taste | Funktion |
|---|---|---|
| Menü | Stick hoch/runter | Strecke wählen |
| Menü | (A) | Strecke auswählen / Rennen starten |
| Menü | (X) | Super League an/aus |
| Vorschau | (B) / (X) | Zurück zum Menü / Landschaft wechseln |
| Rennen | Lenkrad mit Grip greifen und drehen | Lenken (stufenlos) |
| Rennen | Stick links/rechts | Lenken (geht immer, hat Vorrang) |
| überall | linken Stick klicken | greifbares Lenkrad an/aus |
| Rennen | rechter Trigger | Gas (analog) |
| Rennen | linker Trigger | Bremse (analog), im Stand rückwärts |
| Rennen | (A) (ohne Lenkrad-Steuerung auch Grip) | Boost |
| Rennen | (X) | Auto umdrehen |
| Rennen | Menü-Taste (links) | Pause |
| Rennen | (B) | Zurück zum Menü |
| Rennen | rechten Stick klicken | 3D-Cockpit ↔ Original-Cockpit |
| Rennen | rechter Stick hoch/runter | Sitzhöhe (3D) bzw. Cockpit-Größe (Original), wird gespeichert |
| überall | (Y) | Blick zentrieren |

Zu Rennbeginn wird die Sitzposition automatisch auf deinen Kopf zentriert. Am besten im Sitzen spielen.

## Aufbau

- `vr/dx_vr.cpp` – Direct3D-9-Emulation auf OpenGL ES 3 mit Shadern (ersetzt `dx_linux.cpp`)
- `vr/vr_game_hooks.inc` – VR-Szene: Fahrersitz-Kamera, Interpolation, 3D-Hintergrund, Cockpit-Panel, Menü-Kino
- `vr/android/main.cpp` – OpenXR, EGL, Controller, Asset-Kopie
- `vr/desktop/test_main.cpp` – Test ohne Brille: rendert VR-Ansichten headless als PNG
- `android/` – Gradle-Projekt, `.github/workflows/build.yml` baut die APK und veröffentlicht sie als Release

Desktop-Test lokal: `cmake -S vr -B build-test -G Ninja && cmake --build build-test && ./build-test/vr_test . /tmp/shots`

## Rechtliches

Privates Fan-Projekt. Stunt Car Racer © Geoff Crammond / MicroStyle. Das Remake hat keine ausdrückliche Lizenz; dieses Repository ist ein Fork davon und nur für den privaten Gebrauch gedacht.

© marween
