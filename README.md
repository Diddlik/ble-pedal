# ESP32-C3 Bluetooth-PTT-Fußpedal

Firmware für ein batterybetriebenes Bluetooth-Fußpedal (Push-to-Talk) auf
Basis eines **ESP32-C3 Super Mini**. Das Gerät erscheint am PC als
Bluetooth-HID-Tastatur **"PTT Bluetooth Pedal"** und sendet beim Treten
die Taste **F13** (Key Down beim Treten, Key Up beim Loslassen). Die Taste
lässt sich **ohne Reflash per BLE** auf F1–F24 ändern (siehe
[Taste ändern](#taste-ändern-ohne-reflash-per-BLE)).

## Hardware

| Bauteil | Anschluss |
|---|---|
| Cherry-Fußschalter | GPIO5 ↔ GND (interner Pull-Up aktiv, LOW = gedrückt) |
| MAX17048 Akkusensor | SDA = GPIO8, SCL = GPIO9, 3V3, GND |
| Akku 18650 | über Buck-Boost auf 3,3 V (VIN/5V-Pin des Super Mini) |
| TP4056 | Lade electronic (Akku → TP4056 → Buck-Boost) |

**Wichtige Pin-Hinweise:**
- **GPIO8/GPIO9** sind Strapping-Pins. GPIO9 muss beim Reset **HIGH** sein
  (der MAX17048-Pull-Up bzw. interne Pull-Up sorgen dafür). GPIO8 nicht für
  eine LED belegen.
- Der Fußschalter hängt zwischen GPIO5 und GND; gedrückt = LOW.

### Optionale Status-LED
In `config.h` ist `PIN_STATUS_LED` standardmäßig `-1` (deaktiviert), da der
ESP32-C3 Super Mini keine eigene steuerbare User-LED hat. Wer eine LED an
z. B. GPIO4 (mit Vorwiderstand gegen GND) angeschlossen hat, setzt dort die
Pinnummer. Muster: langsam blinken = wartet auf Verbindung, schnell blinken =
Pairing-Modus, kurzer Blitz = Verbindung da, periodisches Blinken = Akku
< 15 % bzw. < 5 %.

## Bauen und Flashen

Voraussetzung: [PlatformIO Core](https://platformio.org/) (`pip install platformio`).

```bash
pio run                     # übersetzen
pio run -t upload           # auf den ESP32-C3 flashen
pio device monitor          # Serieller Monitor (115200 Baud)
```

**Flashen am Super Mini:** Am USB-C-Port hilft es ggf., die BOOT-Taste
(GPIO9) beim Einstecken/Reset gedrückt zu halten, damit der Bootloader
anspringt. Alternativ über einen externen USB-UART-Adapter an TX0/RX0.

## Bedienung

### PTT (Normalbetrieb)
Das Pedal sendet die konfigurierte Taste (standardmäßig F13), sobald eine
BLE-Verbindung besteht. Nach einem Verbindungsabbruch verbindet sich Windows
automatisch erneut (Bonding ist dauerhaft im NVS gespeichert).

### Taste ändern (ohne Reflash, per BLE)
Die aktive Taste wird im NVS gespeichert und lässt sich über eine eigene
BLE-Schnittstelle ändern — kein Neuaufspielen nötig:

| | |
|---|---|
| Service | `0xFFE1` |
| Charakteristik | `0xFFE2` (Read + Write) |
| Schreib-Werte | `F1`–`F24` (z. B. `F14`), dezimaler HID-Usage (z. B. `105`) oder Hex (z. B. `0x69`) |
| Gültiger Bereich | F1–F24 bzw. HID-Usage `0x04`–`0x77` |
| Read | liefert den aktuellen Wert als Text (z. B. `F13`) |

**Vorgehen:**
1. **Bluetooth am PC ausschalten** — das Pedal akzeptiert nur eine
   gleichzeitige BLE-Verbindung; solange Windows verbunden ist, sendet das
   Pedal nicht und ist für apps nicht erreichbar. (Die Windows-Bluetooth-
   Einstellungen selbst können Charakteristika nicht bearbeiten.)
2. Eine BLE-App öffnen: **„Bluetooth LE Explorer"** (Microsoft Store) oder
   **nRF Connect** — auf dem Smartphone/Tablet, dann ist nur Schritt 1 am PC
   nötig.
3. **„PTT Bluetooth Pedal"** suchen und verbinden.
4. Service `ffe1` → Charakteristik `ffe2` → neuen Wert schreiben, z. B. `F14`.
5. Bluetooth am PC wieder einschalten — das Pedal verbindet neu, die neue
   Taste ist aktiv und bleibt bis zur nächsten Änderung gespeichert
   (überlebt Neustart und Deep Sleep).

Hinweise:
- `PTT_KEY` in `config.h` ist nur der Werks-Default für den allerersten Boot;
  danach gilt der NVS-Wert.
- Die F13–F24-Unterstützung setzt den gepatchten Report-Descriptor
  (Logical/Usage-Maximum `0x77`) in `lib/esp32-ble-keyboard` voraus — dieser
  ist im Projekt enthalten.

### Pairing (neuer Computer / erneute Kopplung)
1. Gerät einschalten (bzw. aus dem Energiesparmodus wecken – **hier keine
   Geste möglich!**).
2. Innerhalb der ersten **3 Sekunden** den Fußschalter drücken (oder ihn
   beim Einschalten bereits gedrückt halten).
3. **10 Sekunden ununterbrochen** halten → Pairing-Modus (Advertising für
   neue Kopplungen, bei bestehender Verbindung wird diese kontrolliert
   getrennt).
4. Vorzeitig loslassen bricht die Geste ab – in dieser Boot-Session kann
   dann nicht mehr gepairt werden (neu einschalten).
5. Der Pairing-Modus endet automatisch nach **120 Sekunden** oder wenn
   erfolgreich verbunden wurde.

Während der Geste und des Pairing-Modus werden **keine** HID-Tasten
gesendet. Vorhandene Bonding-Informationen werden niemals gelöscht.

### Energiesparmodus
Nach **5 Minuten ohne Betätigung** geht das Gerät in Deep Sleep (µA-Bereich).
Der Fußschalter weckt das Gerät (GPIO5, LOW). Nach dem Aufwachen:
- keine Pairing-Geste mehr in dieser Session,
- BLE startet neu, Windows verbindet automatisch mit dem gespeicherten Bond,
- war der Schalter beim Wecken/Vorführen schon gedrückt, wird der Druck nach
  dem Verbindungsaufbau gesendet (geht nicht verloren). Ein sehr kurzer Tip
  während des Reconnects (< 1–2 s) kann naturgemäß verloren gehen.

Bei gedrücktem Schalter wechselt das Gerät **nie** in den Schlaf (sonst wäre
ein zuverlässiges Key Up unmöglich).

## Konfiguration (`src/config.h`)

| Parameter | Standard | Bedeutung |
|---|---|---|
| `PTT_KEY` | `KEY_F13` | Werks-Default; die aktive Taste wird per BLE geändert und im NVS gemerkt |
| `PTT_MODIFIER` | `0x00` | Modifier für Kombinationen, z. B. `KEY_LEFT_CTRL` |
| `DEVICE_NAME` | `"PTT Bluetooth Pedal"` | BLE-Name |
| `INACTIVITY_TIMEOUT_MS` | 300000 | Schlafverzögerung |
| `ENABLE_DEEP_SLEEP` | 1 | Deep Sleep ein/aus |
| `BLE_TX_POWER` | `ESP_POWER_LEVEL_0DBM` | Sendeleistung |
| `PIN_STATUS_LED` | `-1` | optionale LED (GPIO4/3 …) |

## Akku-Anzeige
Der MAX17048 liefert Spannung und Ladezustand über I²C. Die Firmware nutzt
den **Standard-Battery-Service** (UUID 0x180F, Characteristic 0x2A19,
Read + Notify) – unter Windows/Android ohne Treiber sichtbar (Bluetooth-
Einstellungen → Gerät → Akku, bzw. Batteriesymbol). Gemessen wird alle
60 s; nur **plausible Werte** (2,5–4,35 V, 0–100 %) werden gesendet. Ein
Sensorfehler beeinträchtigt die PTT-Funktion nicht – es wird dann einfach kein Wert
aktualisiert.

## Bekannte Grenzen
- **Light Sleep ist auf dem ESP32-C3 mit aktiver BLE-Verbindung nicht
  möglich** (der Stack hält die Verbindung im Sleep-Modus nicht). Deshalb
  Deep Sleep mit Neustart + Reconnect; das ist die batterieschonendste
  praktikable Lösung.
- BLE-HID-Tastaturen können von Windows aus sicherheitstechnisch nicht
  „dauerhaft" im Pairing-Modus bleiben; 120 s sind ausreichend für die
  Kopplung.
- Die Zielanwendung muss die konfigurierte Taste belegen; per BLE sind
  F1–F24 (bzw. HID-Usage `0x04`–`0x77`) einstellbar.

## Projektstruktur

```
ptt-bluetooth-pedal/
├── platformio.ini
├── README.md
├── lib/
│   └── esp32-ble-keyboard/   gepatchte BLE-HID-Tastatur-Bibliothek
└── src/
    ├── config.h            alle Parameter
    ├── main.cpp            Verdrahtung/State-Machine
    ├── PedalManager.*      entprellter Fußschalter
    ├── PairingManager.*    Geste + Pairing-Modus
    ├── BluetoothManager.*  BLE-HID + Battery Service + Reconnect
    ├── BatteryManager.*    MAX17048 über I²C
    └── PowerManager.*      Deep Sleep + RTC-Flags
```