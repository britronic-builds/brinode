# BriNode

[English](README.md) | **Deutsch**

Firmware für M5Stack Core2 und CoreS3 (ESP32), die LEGO®-Züge und -Modelle mit Powered Up
über Bluetooth steuert: per Touch am Gerät, im Browser eines Tablets, mit der
Powered-Up-Fernbedienung oder mit Programmen, die Kinder aus Bildern bauen (BriCode). Servos,
Schrittmotoren und weitere Lichter sind geplant. BriNode ist die Firmware des Projekts
BriTronic.

> LEGO® ist eine Marke der LEGO Gruppe, die dieses Projekt weder sponsert noch autorisiert
> oder unterstützt.

Die englische Fassung ist die Hauptfassung. Die übrige Dokumentation gibt es nur auf
Englisch.

**Stand:** früh, aber in Benutzung: Fahren per Touch, Tablet und Fernbedienung, Geräusche,
Licht und Bildprogramme funktionieren auf einem Core2 mit einem echten Zug. Für den CoreS3
wird nur kompiliert, getestet ist er nicht. Einzelheiten: [docs/STATUS.md](docs/STATUS.md). Bauen und Aufspielen:
[firmware/README.md](firmware/README.md).

## Was das System können soll

| Meilenstein | Funktion |
|---|---|
| M1 | Zug-Hub und Fernbedienung am Touch-Display finden, verbinden und testen |
| M2 | Programme laufen auf dem Gerät; Weboberfläche mit einem Führerstand in Echtzeit |
| M3 | Programmeditor für Kinder (Bilderkette → Wenn-Dann → Blockly) |
| M4 | M5Stack-Module: Servos, Schrittmotoren, Licht, eigene Sensoren |
| M5 | Veröffentlichung (Arduino Library Manager, Dokumentation, Beispiele) |

## Wo der M5Stack hinkommt

Er muss nicht auf dem Zug mitfahren. Die Firmware ist überall dieselbe:

- **Als Bedienpult oder neben den Gleisen:** Er erreicht die LEGO-Hubs über Bluetooth.
- **Auf dem Zug:** Ton, Display und Licht fahren mit.
- **Mehrere zusammen (geplant):** zum Beispiel einer am Bahnhof für Schranken und Lampen und je
  einer auf drei Zügen. Jedes Gerät kann Hauptgerät oder Satellit sein; verbunden sind sie über
  WLAN. Einzelheiten: [docs/satellites.md](docs/satellites.md).

## Repositories

| Repository | Inhalt |
|---|---|
| `britronic-builds/brinode` (dieses) | Gesamtdokumentation, Firmware, Bildersatz und eigene Seiten der Weboberfläche |
| [britronic-builds/brisignal](https://github.com/britronic-builds/brisignal) | BriSignal: eigenständige Arduino-Bibliothek für das LEGO Wireless Protocol 3 |
| [britronic-builds/bricode](https://github.com/britronic-builds/bricode) | BriCode: Programmieren für Kinder für beliebige Geräte: Verträge, Interpreter, Editor, Simulator |

Warum sie so aufgeteilt sind: [docs/architecture.md](docs/architecture.md#repositories).

## Dokumentation

| Dokument | Inhalt |
|---|---|
| [CLAUDE.md](CLAUDE.md) | Einstieg und Regeln für alle, die das Repository ändern |
| [docs/research.md](docs/research.md) | Rechercheergebnisse, Bibliotheken, Quellen |
| [docs/architecture.md](docs/architecture.md) | Systemarchitektur, Repositories, Schichten |
| [docs/hardware.md](docs/hardware.md) | M5Stack-Varianten, Module, LEGO-Geräte |
| [docs/satellites.md](docs/satellites.md) | Mehrere M5Stacks: Hauptgerät und Satelliten (geplant) |
| [docs/base-x.md](docs/base-x.md) | M5Stack Base X: Erkenntnisse, wird nicht verfolgt |
| [docs/kids-ui.md](docs/kids-ui.md) | Programmieren für Kinder: was dieses Repository beiträgt (das Konzept steht in BriCode) |
| [docs/program-format.md](docs/program-format.md) | Bezug auf Geräte und Abbildung der Fähigkeiten (das Programmformat steht in BriCode) |
| [docs/device-api.md](docs/device-api.md) | Schnittstelle zwischen Weboberfläche und Gerät |
| [docs/roadmap.md](docs/roadmap.md) | Meilensteine, Arbeitspakete, Abhängigkeiten |
| [docs/workpackages/](docs/workpackages/) | Eine Aufgabe je Umsetzungssitzung, für noch nicht fertige Pakete |
| [docs/decisions.md](docs/decisions.md) | Getroffene Entscheidungen und offene Fragen |

Lizenz: [GPL-3.0](LICENSE), mit einer Zusatzerlaubnis für die nur binär verfügbaren
Bibliotheken von Espressif. Schriften und Bibliotheken behalten ihre eigenen Lizenzen, siehe
[NOTICE](NOTICE).
