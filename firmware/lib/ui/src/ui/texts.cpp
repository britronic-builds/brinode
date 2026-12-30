#include "ui/texts.h"

#include <cstddef>

namespace lpu {
namespace ui {

namespace {

constexpr size_t kLanguages = 2;

// Order as in enum Text: German, English.
constexpr const char* kTexts[][kLanguages] = {
    {"Geräte", "Devices"},
    {"Programme", "Programs"},
    {"Optionen", "Settings"},  // "Einstellungen" is too wide for a tile
    {"Kommt bald", "Coming soon"},
    {"Selbsttest", "Self-test"},
    {"Deutsch", "English"},
    {"Tippe auf das Feld", "Tap the square"},
    {"Test läuft …", "Testing …"},
    {"Rot, Grün, Blau von links\nund Schrift gut lesbar?",
     "Red, green, blue from the left\nand text easy to read?"},
    {"Ja", "Yes"},
    {"Nein", "No"},
    {"Bestanden", "Passed"},
    {"Fehler", "Failed"},
    {"Nochmal", "Again"},
    {"WLAN", "Wi-Fi"},
    {"Netz wählen", "Networks"},
    {"Name", "Name"},
    {"Suche …", "Searching …"},
    {"Kein Netz gefunden", "No network found"},
    {"offen", "open"},
    {"Verbinde mit", "Connecting to"},
    {"Passwort", "Password"},
    {"Update", "Update"},
    {"Passwort falsch", "Wrong password"},
    {"Netz nicht gefunden", "Network not found"},
    {"Verbindung fehlgeschlagen", "Connection failed"},
    {"Nur Buchstaben, Ziffern und -", "Only letters, digits and -"},
    {"Mindestens 8 Zeichen", "At least 8 characters"},
    {"Update läuft …", "Updating …"},
    {"Neustart …", "Restarting …"},
    {"Update fehlgeschlagen", "Update failed"},
    {"Suchen", "Search"},
    {"Noch kein Gerät", "No device yet"},
    {"Grüne Taste am Gerät drücken", "Press the green button"},
    {"verbinde …", "connecting …"},
    {"verbunden", "connected"},
    {"getrennt, suche …", "lost, searching …"},
    {"fehlgeschlagen", "failed"},
    {"Kein Platz für noch ein Gerät", "No room for another device"},
    {"Bluetooth startet nicht", "Bluetooth does not start"},
    {"Zug", "Train"},
    {"Fernbedienung", "Remote"},
    {"Unbekannt", "Unknown"},
    {"Motor", "Motor"},
    {"Licht", "Light"},
    {"Lampe am Hub", "Lamp of the hub"},
    {"Farbsensor", "Color sensor"},
    {"LEGO-Test", "LEGO test"},
    {"Zug und Fernbedienung einschalten:\ngrüne Taste, bis die Lampe blinkt",
     "Switch on the train and the remote:\ngreen button until the light blinks"},
    {"Grüne Taste am Zug drücken", "Press the green button on the train"},
    {"Drücke die leuchtende Taste", "Press the lit button"},
    {"Der Motor startet gleich.\nZug festhalten oder auf die\nSeite legen. Bereit?",
     "The motor is about to start.\nHold the train or lay it on\nits side. Ready?"},
    {"Motor läuft …\nZug festhalten!", "Motor is running …\nHold the train!"},
    {"Räder erst vorwärts, dann\nrückwärts, dann langsam\nund schnell gedreht?",
     "Wheels turned forwards, then\nbackwards, then slowly\nand fast?"},
    {"Leuchtet der Zug grün und\ndie Fernbedienung rot?",
     "Is the train lit green and\nthe remote control red?"},
    {"Höchsttempo", "Top speed"},
    {"Seite", "Side"},
    {"nichts", "nothing"},
    {"Tempo-Stufe", "Speed step"},
    {"Grüne Taste", "Green button"},
    {"Not-Halt", "Stop all"},
    {"aus", "off"},
    {"Kopplung löschen", "Forget device"},
    {"Wirklich löschen?", "Really forget?"},
    {"%d x leuchtende Taste", "%d x the lit button"},
    {"Haben sich die Räder erst\nvorwärts und dann\nrückwärts gedreht?",
     "Did the wheels turn\nforwards first and then\nbackwards?"},
    {"Leuchten Zug und\nFernbedienung in\nderselben Farbe?",
     "Do the train and the\nremote control shine in\nthe same color?"},
    {"USB-Kabel abziehen, Gerät\nauf den Tisch legen und\nloslassen. Bereit?",
     "Unplug the USB cable, put the\ndevice on the table and let go.\nReady?"},
    {"Fühlt sich das Tippen\nbesser an als vorher?", "Does tapping feel better\nthan before?"},
    {"Noch kein Programm.\nAm Tablet eins bauen!", "No program yet.\nBuild one on the tablet!"},
    {"Zug einschalten", "Switch on train"},
    {"Passt nicht", "Does not fit"},
    {"War die Hupe zu hören?", "Did you hear the horn?"},
    {"Klang das wie ein Zug:\nanfahren, fahren, bremsen?",
     "Did that sound like a train:\nstarting, running, braking?"},
    {"Akku leer, bitte laden", "Battery empty, please charge"},
    {"USB-Kabel abziehen", "Unplug the USB cable"},
    {"USB-Kabel wieder\neinstecken", "Plug in the USB cable\nagain"},
    {"Gleich wird es dunkel.\nDann einmal tippen.", "It is about to get dark.\nThen tap once."},
    {"Messung: Das Display wird\neine Minute dunkel.\nBitte nicht tippen und das\nKabel nicht "
     "einstecken.",
     "Measuring: the display turns\ndark for a minute. Please do\nnot tap, and leave the "
     "cable\nunplugged."},
    {"Leuchten beide Seiten gleich:\nrot, grün, blau, weiß,\nLauflicht, Regenbogen?",
     "Do both sides shine alike:\nred, green, blue, white,\nrunning light, rainbow?"},
    {"Zug und Fernbedienung ausschalten.\nZug einschalten und warten, bis er da ist.\n"
     "Dann die Fernbedienung einschalten.",
     "Switch off the train and the remote.\nSwitch on the train and wait until it is here.\n"
     "Then switch on the remote."},
};
static_assert(sizeof(kTexts) / sizeof(kTexts[0]) == static_cast<size_t>(Text::Count),
              "every text needs an entry");

Language currentLanguage = Language::German;

}  // namespace

void setLanguage(Language language) { currentLanguage = language; }

Language language() { return currentLanguage; }

const char* text(Text id) {
  if (id >= Text::Count) return "";
  return kTexts[static_cast<size_t>(id)][static_cast<size_t>(currentLanguage)];
}

}  // namespace ui
}  // namespace lpu
