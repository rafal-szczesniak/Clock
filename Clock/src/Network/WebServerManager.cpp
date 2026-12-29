#include "WebServerManager.h"

#include "WiFiManager.h"
#include "../Time/TimeManager.h"
#include "../Time/SyncHistoryManager.h"
#include "../Storage/StorageManager.h"
#include "../Display/DisplayManager.h"
#include "../Config/WeatherData.h"

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
//#include <SdFat.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

// ==========================================
// SERWER WWW
// ==========================================

static WebServer server(80);
static Inkplate* rtcDisplay = nullptr;
static WeatherData* weatherData = nullptr;

// ==========================================
// PLIKI HISTORII CSV
// ==========================================

static bool isHistoryFileName(const char* name) {

    if (name == nullptr || strlen(name) != 24) {
        return false;
    }

    // Measurements_YYYY-MM.csv

    if (strncmp(name, "Measurements_", 13) != 0) {
        return false;
    }

    for (int i = 13; i < 17; ++i) {
        if (name[i] < '0' || name[i] > '9') {
            return false;
        }
    }

    if (name[17] != '-') {
        return false;
    }

    if (name[18] < '0' || name[18] > '9') {
        return false;
    }

    if (name[19] < '0' || name[19] > '9') {
        return false;
    }

    int month = (name[18] - '0') * 10 + (name[19] - '0');

    if (month < 1 || month > 12) {
        return false;
    }

    return strcmp(name + 20, ".csv") == 0;
}


static bool isBatteryHistoryFileName(const char* name) {
    if (name == nullptr || strlen(name) != 19) return false;
    if (strncmp(name, "Battery_", 8) != 0) return false;
    for (int i = 8; i < 12; ++i) {
        if (name[i] < '0' || name[i] > '9') return false;
    }
    if (name[12] != '-') return false;
    if (name[13] < '0' || name[13] > '9' ||
        name[14] < '0' || name[14] > '9') return false;
    int month = (name[13] - '0') * 10 + (name[14] - '0');
    if (month < 1 || month > 12) return false;
    return strcmp(name + 15, ".csv") == 0;
}

static SdFile uploadFile;
static bool uploadInProgress = false;
static bool uploadFailed = false;
static bool uploadFileCreated = false;
static size_t uploadBytesWritten = 0;
static char uploadPath[80] = {0};
static char uploadError[96] = {0};

// ==========================================
// INFORMACJE O PLIKACH HISTORII
// ==========================================

struct HistoryFileInfo {
    char name[32];
    uint32_t size;
};

// ==========================================
// LISTA PLIKOW HISTORII
// ==========================================

static void handleHistoryFiles() {

    if (rtcDisplay == nullptr || rtcDisplay->sdCardInit() == 0) {

        server.send(
            500,
            "application/json",
            "{\"success\":false,\"message\":\"Karta SD niedostępna\"}"
        );

        return;
    }

    SdFat& sd = rtcDisplay->getSdFat();

    SdFile root;

    if (!root.open("/")) {

        server.send(
            500,
            "application/json",
            "{\"success\":false,\"message\":\"Nie można otworzyć katalogu SD\"}"
        );

        return;
    }

    HistoryFileInfo files[64];
    size_t count = 0;

    SdFile entry;

    while (entry.openNext(&root, O_RDONLY)) {

        if (!entry.isDir() && count < 64) {

            char name[64] = {0};

            if (entry.getName(name, sizeof(name))) {

                const char* cleanName = name;

                while (*cleanName == '/') {
                    ++cleanName;
                }

                if (isHistoryFileName(cleanName)) {

                    strncpy(
                        files[count].name,
                        cleanName,
                        sizeof(files[count].name) - 1
                    );

                    files[count].name[
                        sizeof(files[count].name) - 1
                    ] = '\0';

                    files[count].size = entry.fileSize();

                    ++count;
                }
            }
        }

        entry.close();
    }

    root.close();

    // Sortowanie chronologiczne według YYYY-MM.

    for (size_t i = 0; i < count; ++i) {

        for (size_t j = i + 1; j < count; ++j) {

            if (strcmp(files[i].name, files[j].name) > 0) {

                HistoryFileInfo temp = files[i];

                files[i] = files[j];
                files[j] = temp;
            }
        }
    }

    String json = "{\"success\":true,\"files\":[";

    for (size_t i = 0; i < count; ++i) {

        if (i > 0) {
            json += ",";
        }

        json += "{\"name\":\"";
        json += files[i].name;
        json += "\",\"size\":";
        json += String(files[i].size);
        json += "}";
    }

    json += "]}";

    server.sendHeader("Cache-Control", "no-store");

    server.send(
        200,
        "application/json",
        json
    );
}

// ==========================================
// POBIERANIE PLIKU HISTORII
// ==========================================

static void handleHistoryDownload() {

    if (rtcDisplay == nullptr) {

        server.send(
            500,
            "text/plain",
            "Karta SD niedostępna"
        );

        return;
    }

    if (!server.hasArg("file")) {

        server.send(
            400,
            "text/plain",
            "Brak nazwy pliku"
        );

        return;
    }

    String requestedName = server.arg("file");

    if (!isHistoryFileName(requestedName.c_str())) {

        server.send(
            400,
            "text/plain",
            "Nieprawidłowa nazwa pliku"
        );

        return;
    }

    if (rtcDisplay->sdCardInit() == 0) {

        server.send(
            500,
            "text/plain",
            "Nie można zainicjalizować karty SD"
        );

        return;
    }

    SdFat& sd = rtcDisplay->getSdFat();

    char path[40];

    snprintf(
        path,
        sizeof(path),
        "/%s",
        requestedName.c_str()
    );

    SdFile file;

    if (!file.open(path, O_RDONLY)) {

        server.send(
            404,
            "text/plain",
            "Nie znaleziono pliku"
        );

        return;
    }

    server.setContentLength(CONTENT_LENGTH_UNKNOWN);

    server.sendHeader(
        "Content-Disposition",
        "attachment; filename=\"" + requestedName + "\""
    );

    server.sendHeader(
        "Cache-Control",
        "no-store"
    );

    server.send(
        200,
        "text/csv; charset=utf-8",
        ""
    );

    uint8_t buffer[512];

    while (true) {

        int bytesRead = file.read(
            buffer,
            sizeof(buffer)
        );

        if (bytesRead <= 0) {
            break;
        }

        server.sendContent(
            reinterpret_cast<const char*>(buffer),
            static_cast<size_t>(bytesRead)
        );

        yield();
    }

    file.close();
}


// ==========================================
// HISTORIA NAPIĘCIA AKUMULATORA
// ==========================================

static void handleBatteryHistoryFiles() {
    if (rtcDisplay == nullptr || rtcDisplay->sdCardInit() == 0) {
        server.send(500, "application/json",
                    "{\"success\":false,\"message\":\"Karta SD niedostępna\"}");
        return;
    }

    SdFile root;
    if (!root.open("/")) {
        server.send(500, "application/json",
                    "{\"success\":false,\"message\":\"Nie można otworzyć katalogu SD\"}");
        return;
    }

    HistoryFileInfo files[64];
    size_t count = 0;
    SdFile entry;

    while (entry.openNext(&root, O_RDONLY)) {
        if (!entry.isDir() && count < 64) {
            char name[64] = {0};
            if (entry.getName(name, sizeof(name))) {
                const char* clean = name;
                while (*clean == '/') ++clean;
                if (isBatteryHistoryFileName(clean)) {
                    strncpy(files[count].name, clean, sizeof(files[count].name)-1);
                    files[count].name[sizeof(files[count].name)-1] = '\0';
                    files[count].size = entry.fileSize();
                    ++count;
                }
            }
        }
        entry.close();
    }
    root.close();

    for (size_t i = 0; i < count; ++i) {
        for (size_t j = i + 1; j < count; ++j) {
            if (strcmp(files[i].name, files[j].name) > 0) {
                HistoryFileInfo temp = files[i];
                files[i] = files[j];
                files[j] = temp;
            }
        }
    }

    String json = "{\"success\":true,\"files\":[";
    for (size_t i = 0; i < count; ++i) {
        if (i) json += ",";
        json += "{\"name\":\"";
        json += files[i].name;
        json += "\",\"size\":";
        json += String(files[i].size);
        json += "}";
    }
    json += "]}";
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", json);
}

static void handleBatteryHistoryDownload() {
    if (rtcDisplay == nullptr || !server.hasArg("file")) {
        server.send(400, "text/plain", "Brak nazwy pliku");
        return;
    }

    String requestedName = server.arg("file");
    if (!isBatteryHistoryFileName(requestedName.c_str())) {
        server.send(400, "text/plain", "Nieprawidłowa nazwa pliku");
        return;
    }

    if (rtcDisplay->sdCardInit() == 0) {
        server.send(500, "text/plain", "Karta SD niedostępna");
        return;
    }

    char path[40];
    snprintf(path, sizeof(path), "/%s", requestedName.c_str());
    SdFile file;
    if (!file.open(path, O_RDONLY)) {
        server.send(404, "text/plain", "Nie znaleziono pliku");
        return;
    }

    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server.sendHeader("Content-Disposition",
                      "attachment; filename=\"" + requestedName + "\"");
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "text/csv; charset=utf-8", "");

    uint8_t buffer[512];
    while (true) {
        int bytesRead = file.read(buffer, sizeof(buffer));
        if (bytesRead <= 0) break;
        server.sendContent(reinterpret_cast<const char*>(buffer),
                           static_cast<size_t>(bytesRead));
        yield();
    }
    file.close();
}

static void handleClearBatteryHistory() {
    if (!clearBatteryVoltageHistory()) {
        server.send(500, "application/json",
                    "{\"success\":false,\"message\":\"Kasowanie historii napięcia nie powiodło się\"}");
        return;
    }
    server.send(200, "application/json", "{\"success\":true}");
}

// ==========================================
// STRONA GLOWNA
// ==========================================

static String escapeHtml(const String& input) {
    String output;
    output.reserve(input.length() + 8);
    for (size_t i = 0; i < input.length(); ++i) {
        char c = input[i];
        if (c == '&') output += "&amp;";
        else if (c == '<') output += "&lt;";
        else if (c == '>') output += "&gt;";
        else if (c == '\"') output += "&quot;";
        else if (c == '\'') output += "&#39;";
        else output += c;
    }
    return output;
}

static void handleRoot() {

    bool staDhcpSaved = true;
    String savedIp, savedMask, savedGateway, savedDns1, savedDns2;
    getWiFiSTAStaticConfig(staDhcpSaved, savedIp, savedMask, savedGateway, savedDns1, savedDns2);

    // Gdy STA korzysta z DHCP i jest polaczone z routerem, pokaz w polach
    // statycznej konfiguracji aktualne parametry otrzymane z serwera DHCP.
    // Uzytkownik moze je od razu wykorzystac po odznaczeniu DHCP.
    if (staDhcpSaved && WiFi.status() == WL_CONNECTED) {
        savedIp = WiFi.localIP().toString();
        savedMask = WiFi.subnetMask().toString();
        savedGateway = WiFi.gatewayIP().toString();
        savedDns1 = WiFi.dnsIP(0).toString();
        savedDns2 = WiFi.dnsIP(1).toString();
    }

    String html;
    html.reserve(18000);

    html += R"rawliteral(
<!DOCTYPE html>
<html lang="pl">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="theme-color" content="#245b85">
<title>InkplateClock</title>
<style>
* { box-sizing: border-box; }
body {
    font-family: Arial, sans-serif;
    background: #edf1f5;
    margin: 0;
    padding: 12px;
    color: #263746;
}
.container {
    max-width: 620px;
    margin: auto;
    background: #fff;
    padding: 16px;
    border-radius: 14px;
}
h1 { color: #245b85; text-align: center; margin: 5px 0 16px; }
.tabs {
    display: flex;
    gap: 6px;
    overflow-x: auto;
    position: sticky;
    top: 0;
    background: white;
    padding: 4px 0 12px;
    z-index: 2;
}
.tab {
    flex: 1 0 auto;
    border: 0;
    border-radius: 9px;
    padding: 13px 5px;
    background: #edf1f5;
    color: #38536a;
    font-size: 13px;
    font-weight: bold;
    margin: 0;
}
.tab.active { background: #245b85; color: white; }
.tab:disabled { opacity: .55; }
.panel { display: none; }
.panel.active { display: block; }
.card {
    background: #edf5fa;
    padding: 15px;
    border-radius: 11px;
    margin: 10px 0;
}
.card h2 { color: #245b85; margin: 0 0 12px; font-size: 18px; }
.measurements {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 10px;
}
.measure {
    background: #f4f7f9;
    border-radius: 10px;
    padding: 14px 10px;
    text-align: center;
}
.measure .label { color: #607586; font-size: 13px; }
.measure .number { color: #245b85; font-size: 29px; font-weight: bold; margin-top: 6px; }
.measure .unit { font-size: 16px; }
.stats {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 10px;
    margin-top: 10px;
}
.stat {
    background: white;
    border-radius: 9px;
    padding: 11px 8px;
    text-align: center;
    font-size: 13px;
}
.stat strong { display: block; margin-top: 5px; font-size: 17px; color: #245b85; }
.stat small { display:block; margin-top:6px; color:#657887; font-size:11px; line-height:1.55; white-space:pre-line; text-align:left; }
.chart-nav { display:grid; grid-template-columns:repeat(2,minmax(0,1fr)); gap:8px; margin-top:8px; }
.chart-nav-button { border:0; border-radius:8px; padding:10px 6px; background:#e8eef3; color:#245b85; font-size:13px; font-weight:600; cursor:pointer; }
.chart-nav-button:disabled { opacity:.45; cursor:default; }
.chart-wrap { background: white; border-radius: 9px; padding: 8px; }
canvas { display: block; width: 100%; height: 190px; }
.chart-note, .muted { color: #657887; font-size: 12px; text-align: center; margin-top: 7px; }
.status { text-align: center; padding: 10px; font-size: 13px; color: #657887; }
.time { font-size: 32px; font-weight: bold; text-align: center; color: #245b85; margin: 10px 0; }
.date { text-align: center; color: #526879; }
.timezone { margin-top: 12px; font-size: 14px; color: #526879; }
.timezone div { padding: 4px 0; }
.value { float: right; font-weight: bold; color: #245b85; }
.clear { clear: both; }
.difference { background: #f1f4f6; padding: 14px; border-radius: 10px; margin: 12px 0; text-align: center; }
.diffValue { color: #245b85; font-size: 23px; font-weight: bold; margin: 9px 0; }
.diffDescription { font-size: 13px; color: #657887; }
.action {
    width: 100%; padding: 14px; background: #245b85; color: white;
    border: 0; border-radius: 9px; font-size: 16px; cursor: pointer; margin-top: 8px;
}
.action:disabled { background: #8799a7; cursor: wait; }
label { display:block; margin:12px 0 5px; color:#38536a; font-size:13px; font-weight:600; }
input[type="text"], input[type="password"] { box-sizing:border-box; width:100%; padding:12px; border:1px solid #c8d4dd; border-radius:8px; background:white; color:#243746; font-size:15px; }
.danger { background: #b83232; }
.danger:disabled { background: #a98b8b; }
.item { border-top: 1px solid #e2e8ed; padding: 12px 3px; font-size: 14px; }
.link { display: block; text-align: center; margin-top: 14px; padding: 12px; background: #edf5fa; color: #245b85; text-decoration: none; border-radius: 8px; }

.history-file {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 10px;
    border-top: 1px solid #e2e8ed;
    padding: 11px 3px;
}
.history-name {
    min-width: 0;
    overflow-wrap: anywhere;
    font-size: 13px;
    color: #38536a;
}
.history-size {
    color: #657887;
    font-size: 11px;
    margin-top: 4px;
}
.download-button {
    flex: 0 0 auto;
    display: inline-block;
    padding: 9px 13px;
    background: #245b85;
    color: white;
    text-decoration: none;
    border-radius: 7px;
    font-size: 13px;
    font-weight: bold;
}

@media (max-width: 380px) {
    .container { padding: 12px; }
    .tab { font-size: 11px; padding-left: 9px; padding-right: 9px; }
    .measure .number { font-size: 25px; }
    canvas { height: 170px; }
}
</style>
</head>
<body>
<div class="container">
<h1>InkplateClock</h1>

<nav class="tabs">
<button class="tab active" data-tab="results">WYNIKI</button>
<button class="tab" data-tab="time">CZAS</button>
<button class="tab" data-tab="memory">PAMIĘĆ</button>
<button class="tab" data-tab="network">SIEĆ</button>
<button class="tab" data-tab="power">ZASILANIE</button>
</nav>

<section id="results" class="panel active">
<div class="card">
<h2>Aktualne pomiary</h2>
<div class="measurements">
<div class="measure">
<div class="label">Temperatura</div>
<div class="number" id="temperature">--.-<span class="unit"> °C</span></div>
</div>
<div class="measure">
<div class="label">Wilgotność</div>
<div class="number" id="humidity">--.-<span class="unit"> %</span></div>
</div>
</div>
<div class="status" id="measurementStatus">Oczekiwanie na dane pomiarowe...</div>
</div>

<div class="card">
<h2>Statystyki — ostatnie 7 dni</h2>
<div class="stats">
<div class="stat"><div>Temperatura MIN / MAX</div><strong id="tempStats">--.- / --.- °C</strong><small id="tempStatsTimes">Daty: -- / --</small></div>
<div class="stat"><div>Wilgotność MIN / MAX</div><strong id="humStats">--.- / --.- %</strong><small id="humStatsTimes">Daty: -- / --</small></div>
<div class="stat"><div>Średnia temperatura</div><strong id="tempAverage">--.- °C</strong></div>
<div class="stat"><div>Średnia wilgotność</div><strong id="humAverage">--.- %</strong></div>
</div>
</div>

<div class="card">
<h2>Temperatura — okres 24 godzin</h2>
<div class="chart-wrap"><canvas id="tempChart"></canvas></div>
<div class="chart-nav">
<button class="chart-nav-button" id="tempOlder" onclick="changeWeatherChartWindow(-1)">← Wcześniejsza doba</button>
<button class="chart-nav-button" id="tempNewer" onclick="changeWeatherChartWindow(1)" disabled>Nowsza doba →</button>
</div>

</div>

<div class="card">
<h2>Wilgotność — okres 24 godzin</h2>
<div class="chart-wrap"><canvas id="humChart"></canvas></div>
<div class="chart-nav">
<button class="chart-nav-button" onclick="changeWeatherChartWindow(-1)">← Wcześniejsza doba</button>
<button class="chart-nav-button" onclick="changeWeatherChartWindow(1)" id="humNewer" disabled>Nowsza doba →</button>
</div>

</div>
<div class="status" id="dataUpdated">Aktualizacja danych: --</div>
</section>

<section id="time" class="panel">
<div class="card">
<h2>Inkplate — RTC</h2>
<div id="espTime" class="time">--:--:--</div>
<div id="espDate" class="date">--.--.----</div>
<div class="timezone">
<div>Czas lokalny: <span id="espLocal" class="value">--:--:--</span></div><div class="clear"></div>
<div>UTC: <span id="espUTC" class="value">--:--:--</span></div><div class="clear"></div>
</div>
</div>
<div class="card">
<h2>Telefon</h2>
<div id="phoneTime" class="time">--:--:--</div>
<div id="phoneDate" class="date">--.--.----</div>
<div class="timezone">
<div>Czas lokalny: <span id="phoneLocal" class="value">--:--:--</span></div><div class="clear"></div>
<div>UTC: <span id="phoneUTC" class="value">--:--:--</span></div><div class="clear"></div>
</div>
</div>
<div class="difference">
<div>Różnica czasu</div><div id="difference" class="diffValue">-- s</div>
<div id="diffDescription" class="diffDescription">Oczekiwanie na odczyt...</div>
</div>
<div class="difference">
<div>Czas od ostatniej synchronizacji</div><div id="lastSync" class="diffValue">Nieznany</div>
<div id="lastSyncDate" class="diffDescription">Ostatnia synchronizacja: brak danych</div>
<div id="lastSyncSource" class="diffDescription">Źródło: nieznane</div>
</div>
<button id="syncButton" class="action" onclick="synchronizeTime()">Ustaw czas z telefonu</button>
<div id="syncStatus" class="status">Synchronizacja ręczna</div>
<div class="card">
<h2>Ostatnie próby synchronizacji</h2>
<div id="syncHistory"><div class="status">Wczytywanie historii...</div></div>
</div>
</section>

<section id="memory" class="panel">
<div class="card">
<h2>Diagnostyka karty SD</h2>
<div class="item">Status karty <span class="value">)rawliteral";

    html += isStorageReady() ? "GOTOWA" : "NIEDOSTĘPNA";

    html += R"rawliteral(</span></div>
<h2>Historia pomiarów</h2>
<p>Historia temperatury i wilgotności zapisywana jest na karcie SD. Poniżej znajdują się pliki miesięczne z zapisanymi pomiarami.</p>
<div id="historyFiles">
    <div class="status">Odczytywanie listy plików...</div>
</div>
<hr style="border:0;border-top:1px solid #e2e8ed;margin:20px 0;">
<h2>Kasowanie historii</h2>
<button id="clearHistoryButton" class="action danger" onclick="clearHistory()">Usuń historię pomiarów</button>
<p>Usunie wyłącznie pliki Measurements_YYYY-MM.csv. Historia napięcia akumulatora i pozostałe pliki CSV pozostaną bez zmian. Statystyki pogodowe zostaną wyzerowane, a bieżący pomiar pozostanie bez zmian.</p>
<div id="clearHistoryStatus" class="status" aria-live="polite"></div>
</div>

<div class="card">
<h2>Przesyłanie plików na kartę SD</h2>
<p class="muted">Wybierz dowolny plik. Maksymalny rozmiar: 1 MB. Pliki są zapisywane w katalogu głównym karty SD.</p>
<input id="uploadFile" type="file" >
<button id="uploadButton" class="action" onclick="uploadSelectedFile()">Prześlij plik</button>
<progress id="uploadProgress" value="0" max="100" style="width:100%;margin-top:12px;display:none;"></progress>
<div id="uploadStatus" class="status">Istniejące pliki nie będą nadpisywane.</div>
</div>
</section>

<section id="network" class="panel">
<div class="card">
<h2>Stan sieci</h2>
<div class="item">Serwer WWW <span class="value">ONLINE</span></div>
<div class="item">WiFi <span class="value">)rawliteral";

    html += getWiFiStatusText();

    html += R"rawliteral(</span></div>
<div class="item">Adres AP <span class="value">)rawliteral";

    html += WiFi.softAPIP().toString();

    html += R"rawliteral(</span></div>
<div class="item">Klienci AP <span class="value">)rawliteral";

    html += String(WiFi.softAPgetStationNum());

    html += R"rawliteral(</span></div>
<div class="item">Adres routera STA <span class="value">)rawliteral";
    html += WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : String("brak połączenia");
    html += R"rawliteral(</span></div>
</div>

<div class="card">
<h2>Konfiguracja punktu dostępowego AP</h2>
<p class="muted">To sieć udostępniana bezpośrednio przez Inkplate. Zmiany nazwy lub hasła zostaną zastosowane po ponownym uruchomieniu urządzenia.</p>
<label for="apSsid">Nazwa sieci (SSID)</label>
<input id="apSsid" type="text" maxlength="32" autocomplete="off" value=")rawliteral";
    html += escapeHtml(getWiFiAPSSID());
    html += R"rawliteral(">
<label for="apPassword">Hasło sieci AP</label>
<input id="apPassword" type="password" maxlength="63" autocomplete="new-password" placeholder="Pozostaw puste, aby nie zmieniać">
<button class="action" onclick="saveAPConfig()">Zapisz konfigurację AP</button>
<div id="apConfigStatus" class="status" aria-live="polite"></div>
</div>

<div class="card">
<h2>Połączenie z routerem Wi-Fi (STA)</h2>
<p class="muted">Punkt dostępowy AP działa niezależnie. Jeśli zapisano dane routera, Inkplate automatycznie próbuje połączyć się z nim po uruchomieniu. Obsługiwane jest Wi-Fi 2,4 GHz.</p>
<button class="action secondary" type="button" onclick="scanWiFiNetworks()">Szukaj dostępnych sieci</button>
<div id="wifiScanStatus" class="status" aria-live="polite">Lista sieci nie została jeszcze pobrana.</div>
<label for="wifiNetworkList">Wybierz znalezioną sieć</label>
<select id="wifiNetworkList" onchange="selectWiFiNetwork()">
<option value="">Najpierw wyszukaj sieci...</option>
</select>
<label for="staSsid">Nazwa sieci routera (SSID) – można wpisać ręcznie, np. dla sieci ukrytej</label>
<input id="staSsid" type="text" maxlength="32" autocomplete="off" value=")rawliteral";
    html += escapeHtml(getWiFiSTA_SSID());
    html += R"rawliteral(">
<label for="staPassword">Hasło routera</label>
<input id="staPassword" type="password" maxlength="63" autocomplete="new-password" placeholder="Puste przy tej samej sieci = zachowaj zapisane hasło">
<label><input id="staDhcp" type="checkbox" )rawliteral";
    html += staDhcpSaved ? "checked" : "";
    html += R"rawliteral( onchange="toggleStaticIP()"> Pobieraj adres automatycznie (DHCP)</label>
<div id="staStaticFields" style="display:)rawliteral";
    html += staDhcpSaved ? "none" : "block";
    html += R"rawliteral(">
<label for="staIp">Statyczny adres IP</label><input id="staIp" type="text" inputmode="decimal" value=")rawliteral";
    html += escapeHtml(savedIp);
    html += R"rawliteral(">
<label for="staMask">Maska podsieci</label><input id="staMask" type="text" inputmode="decimal" value=")rawliteral";
    html += escapeHtml(savedMask);
    html += R"rawliteral(">
<label for="staGateway">Brama</label><input id="staGateway" type="text" inputmode="decimal" value=")rawliteral";
    html += escapeHtml(savedGateway);
    html += R"rawliteral(">
<label for="staDns1">DNS 1</label><input id="staDns1" type="text" inputmode="decimal" value=")rawliteral";
    html += escapeHtml(savedDns1);
    html += R"rawliteral(">
<label for="staDns2">DNS 2</label><input id="staDns2" type="text" inputmode="decimal" value=")rawliteral";
    html += escapeHtml(savedDns2);
    html += R"rawliteral(">
</div>
<button class="action" onclick="saveSTAConfig()">Zapisz dane i połącz</button>
<button class="action secondary" onclick="connectSavedSTA()">Połącz z zapisaną siecią</button>
<button class="action danger" onclick="disconnectSTA()">Rozłącz STA</button>
<div id="staConfigStatus" class="status" aria-live="polite"></div>
</div>
</section>

<section id="power" class="panel">
<div class="card">
<h2>Zasilanie akumulatorowe</h2>

<div class="measure">
    <div class="label">Napięcie akumulatora</div>
    <div class="number" id="batteryVoltage">
        --.--<span class="unit"> V</span>
    </div>
</div>

<div class="status" id="batteryStatus">
Oczekiwanie na odczyt napięcia...
</div>

<div class="muted">
Odczyt z układu pomiarowego Inkplate 5 V2.
</div>
</div>

<div class="card">
<h2>Napięcie akumulatora</h2>
<div class="chart-wrap"><canvas id="batteryChart"></canvas></div>
<div class="chart-nav">
<button class="chart-nav-button" id="batteryOlder" onclick="changeBatteryChartWindow(-1)">← Wcześniejsza doba</button>
<button class="chart-nav-button" id="batteryNewer" onclick="changeBatteryChartWindow(1)" disabled>Nowsza doba →</button>
</div>
</div>

<div class="card">
<h2>Historia napięcia akumulatora</h2>
<div class="muted">Pliki miesięczne CSV.</div>
<div id="batteryHistoryFiles" class="status">Odczytywanie historii...</div>
<button id="clearBatteryHistoryButton" class="action danger"
        onclick="clearBatteryHistory()">Wyczyść historię napięcia</button>
<div id="clearBatteryHistoryStatus" class="status"></div>
</div>
</section>

</div>

<script>
document.querySelectorAll('.tab').forEach(button => {
    button.addEventListener('click', () => {
        if (button.disabled) return;

        document.querySelectorAll('.tab').forEach(item => item.classList.remove('active'));
        document.querySelectorAll('.panel').forEach(item => item.classList.remove('active'));

        button.classList.add('active');
        document.getElementById(button.dataset.tab).classList.add('active');

        if (button.dataset.tab === 'results') loadWeatherData();
        if (button.dataset.tab === 'memory') loadHistoryFiles();
        if (button.dataset.tab === 'power') { loadBatteryHistoryFiles(); loadBatteryData(); loadBatteryChartData(); }
    });
});

async function postWiFiConfig(url, ssid, password, statusId) {
    const status = document.getElementById(statusId);
    status.textContent = 'Zapisywanie konfiguracji...';
    try {
        const body = new URLSearchParams();
        body.set('ssid', ssid);
        body.set('password', password);
        const response = await fetch(url, {
            method: 'POST',
            headers: {'Content-Type':'application/x-www-form-urlencoded'},
            body: body.toString(),
            cache: 'no-store'
        });
        const data = await response.json();
        if (!response.ok || !data.success) throw new Error(data.message || 'Nie udało się zapisać ustawień');
        status.textContent = data.message;
        if (statusId === 'apConfigStatus') document.getElementById('apPassword').value = '';
        if (statusId === 'staConfigStatus') document.getElementById('staPassword').value = '';
    } catch (error) {
        status.textContent = 'Błąd: ' + error.message;
    }
}

function saveAPConfig() {
    postWiFiConfig('/wifi-ap-config', document.getElementById('apSsid').value.trim(),
        document.getElementById('apPassword').value, 'apConfigStatus');
}

async function saveSTAConfig() {
    const status = document.getElementById('staConfigStatus');
    const ssid = document.getElementById('staSsid').value.trim();
    const password = document.getElementById('staPassword').value;
    if (!ssid) { status.textContent = 'Wybierz lub wpisz nazwę sieci.'; return; }
    status.textContent = 'Zapisywanie danych sieci...';
    try {
        const body = new URLSearchParams();
        body.set('ssid', ssid);
        body.set('password', password);
        body.set('dhcp', document.getElementById('staDhcp').checked ? '1' : '0');
        ['ip','mask','gateway','dns1','dns2'].forEach(key => body.set(key, document.getElementById('sta' + key.charAt(0).toUpperCase() + key.slice(1)).value.trim()));
        const response = await fetch('/wifi-sta-config', {method:'POST', headers:{'Content-Type':'application/x-www-form-urlencoded'}, body:body.toString(), cache:'no-store'});
        const data = await response.json();
        if (!response.ok || !data.success) throw new Error(data.message || 'Nie udało się zapisać danych');
        document.getElementById('staPassword').value = '';
        status.textContent = data.message || 'Dane zapisane. Rozpoczęto łączenie STA.';
    } catch (error) { status.textContent = 'Błąd: ' + error.message; }
}

function toggleStaticIP() { document.getElementById('staStaticFields').style.display = document.getElementById('staDhcp').checked ? 'none' : 'block'; }

function selectWiFiNetwork() {
    const select = document.getElementById('wifiNetworkList');
    if (select.value) document.getElementById('staSsid').value = select.value;
}

async function scanWiFiNetworks() {
    const status = document.getElementById('wifiScanStatus');
    const select = document.getElementById('wifiNetworkList');
    status.textContent = 'Skanowanie sieci Wi-Fi...';
    select.innerHTML = '<option value="">Skanowanie...</option>';
    try {
        const start = await fetch('/wifi-scan-start', {cache:'no-store'});
        const startData = await start.json();
        if (!start.ok || !startData.success) throw new Error(startData.message || 'Nie udało się rozpocząć skanowania');
        let result = null;
        for (let attempt = 0; attempt < 20; attempt++) {
            await new Promise(resolve => setTimeout(resolve, 500));
            const response = await fetch('/wifi-scan-results', {cache:'no-store'});
            result = await response.json();
            if (result.status !== 'running') break;
        }
        if (!result || result.status === 'running') throw new Error('Skanowanie trwa zbyt długo. Spróbuj ponownie.');
        if (result.status !== 'complete') throw new Error(result.message || 'Skanowanie nie powiodło się');
        select.innerHTML = '';
        if (!result.networks.length) {
            select.innerHTML = '<option value="">Nie znaleziono sieci</option>';
            status.textContent = 'Nie znaleziono dostępnych sieci. Możesz wpisać SSID ręcznie.';
            return;
        }
        select.innerHTML = '<option value="">Wybierz sieć...</option>';
        result.networks.forEach(network => {
            const option = document.createElement('option');
            option.value = network.ssid;
            option.textContent = network.ssid + ' (' + network.rssi + ' dBm, ' + network.security + ')';
            select.appendChild(option);
        });
        status.textContent = 'Znaleziono sieci: ' + result.networks.length + '. Wybierz właściwą pozycję.';
    } catch (error) {
        status.textContent = 'Błąd skanowania: ' + error.message;
        select.innerHTML = '<option value="">Skanowanie niedostępne</option>';
    }
}

async function connectSavedSTA() {
    const status = document.getElementById('staConfigStatus');
    status.textContent = 'Uruchamianie połączenia STA...';
    try {
        const response = await fetch('/wifi-sta-connect', {method:'POST', cache:'no-store'});
        const data = await response.json();
        if (!response.ok || !data.success) throw new Error(data.message || 'Nie udało się uruchomić STA');
        status.textContent = data.message;
    } catch (error) { status.textContent = 'Błąd: ' + error.message; }
}

async function disconnectSTA() {
    const status = document.getElementById('staConfigStatus');
    try {
        const response = await fetch('/wifi-sta-disconnect', {method:'POST', cache:'no-store'});
        const data = await response.json();
        if (!response.ok || !data.success) throw new Error(data.message || 'Nie udało się rozłączyć STA');
        status.textContent = data.message;
    } catch (error) { status.textContent = 'Błąd: ' + error.message; }
}

let weatherChartDaysBack = 0;
let batteryChartDaysBack = 0;

function getPhoneTimezoneOffset() {
    return new Date().getTimezoneOffset();
}

function formatChartDateTime(epochSeconds) {
    return new Date(epochSeconds * 1000).toLocaleString('pl-PL', {
        day:'2-digit', month:'2-digit', hour:'2-digit', minute:'2-digit'
    });
}

function changeWeatherChartWindow(direction) {
    weatherChartDaysBack = Math.max(0, weatherChartDaysBack - direction);
    document.getElementById('tempNewer').disabled = weatherChartDaysBack === 0;
    document.getElementById('humNewer').disabled = weatherChartDaysBack === 0;
    loadWeatherChartData();
}

function changeBatteryChartWindow(direction) {
    batteryChartDaysBack = Math.max(0, batteryChartDaysBack - direction);
    document.getElementById('batteryNewer').disabled = batteryChartDaysBack === 0;
    loadBatteryChartData();
}

function drawChart(canvasId, rangeId, points, field, color, unit, windowEndEpoch) {

    const canvas = document.getElementById(canvasId);
    const rect = canvas.getBoundingClientRect();
    const dpr = window.devicePixelRatio || 1;

    const width = Math.max(260, Math.floor(rect.width));
    const height = Math.max(150, Math.floor(rect.height));

    canvas.width = Math.floor(width * dpr);
    canvas.height = Math.floor(height * dpr);

    const ctx = canvas.getContext('2d');

    ctx.scale(dpr, dpr);
    ctx.clearRect(0, 0, width, height);

    const valid = points.filter(p => Number.isFinite(p[field]));

    if (!valid.length) {

        ctx.fillStyle = '#657887';
        ctx.font = '13px Arial';
        ctx.textAlign = 'center';

        ctx.fillText(
            'Brak danych w wybranym okresie 24 godzin',
            width / 2,
            height / 2
        );

        return;
    }

    const now = Number(windowEndEpoch);
    const oldest = now - 86400;
    const chartPoints = valid.map(point => ({
        timestamp: Number(point.timestamp) + 946684800,
        value: Number(point[field])
    })).filter(point =>
        Number.isFinite(point.timestamp) &&
        Number.isFinite(point.value) &&
        point.timestamp >= oldest &&
        point.timestamp <= now + 60
    ).sort((a, b) => a.timestamp - b.timestamp);

    if (!chartPoints.length) {
        ctx.fillStyle = '#657887';
        ctx.font = '13px Arial';
        ctx.textAlign = 'center';
        ctx.fillText('Brak danych w wybranym okresie 24 godzin', width / 2, height / 2);
        return;
    }

    let rawMin = Math.min(...chartPoints.map(p => p.value));
    let rawMax = Math.max(...chartPoints.map(p => p.value));

    // Margines 2 jednostek przed zaokrągleniem do wielokrotności 5.

    let min = Math.floor((rawMin - 2) / 5) * 5;
    let max = Math.ceil((rawMax + 2) / 5) * 5;

    if (max <= min) {
        min -= 5;
        max += 5;
    }

    const left = 38;
    const right = width - 10;
    const top = 12;
    const bottom = height - 24;

    const plotWidth = right - left;
    const plotHeight = bottom - top;

    ctx.font = '11px Arial';
    ctx.textAlign = 'right';
    ctx.textBaseline = 'middle';
    ctx.fillStyle = '#526879';

    for (let i = 0; i <= 5; i++) {

        const y = top + plotHeight * i / 5;
        const value = max - (max - min) * i / 5;

        ctx.strokeStyle = '#dce4e9';
        ctx.lineWidth = 1;

        ctx.beginPath();
        ctx.moveTo(left, y);
        ctx.lineTo(right, y);
        ctx.stroke();

        ctx.fillText(
            String(Math.round(value)),
            left - 6,
            y
        );
    }

    ctx.fillStyle = '#526879';
    ctx.textAlign = 'left';
    ctx.textBaseline = 'top';

    ctx.fillText(formatChartDateTime(oldest), left, bottom + 7);

    ctx.textAlign = 'right';

    ctx.fillText(formatChartDateTime(now), right, bottom + 7);

    // Punkty z ostatnich 24 godzin, posortowane chronologicznie.

    // Łączenie punktów, jeśli przerwa nie przekracza 10 minut.

    ctx.strokeStyle = color;
    ctx.lineWidth = 2;
    ctx.lineCap = 'round';
    ctx.lineJoin = 'round';

    for (let i = 1; i < chartPoints.length; i++) {

        const previous = chartPoints[i - 1];
        const current = chartPoints[i];

        if (current.timestamp - previous.timestamp > 600) {
            continue;
        }

        const x1 = left + Math.max(
            0,
            Math.min(1, (previous.timestamp - oldest) / 86400)
        ) * plotWidth;

        const y1 = bottom -
            ((previous.value - min) / (max - min)) * plotHeight;

        const x2 = left + Math.max(
            0,
            Math.min(1, (current.timestamp - oldest) / 86400)
        ) * plotWidth;

        const y2 = bottom -
            ((current.value - min) / (max - min)) * plotHeight;

        ctx.beginPath();
        ctx.moveTo(x1, y1);
        ctx.lineTo(x2, y2);
        ctx.stroke();
    }

    // Punkty pomiarowe.

    chartPoints.forEach(point => {

        const x = left + Math.max(
            0,
            Math.min(1, (point.timestamp - oldest) / 86400)
        ) * plotWidth;

        const y = bottom -
            ((point.value - min) / (max - min)) * plotHeight;

        ctx.beginPath();
        ctx.arc(x, y, 3.2, 0, Math.PI * 2);

        ctx.fillStyle = color;
        ctx.fill();
    });

}


function drawBatteryChart(points, windowEndEpoch) {
    const canvas = document.getElementById('batteryChart');
    const rect = canvas.getBoundingClientRect();
    const dpr = window.devicePixelRatio || 1;
    const width = Math.max(260, Math.floor(rect.width));
    const height = Math.max(150, Math.floor(rect.height));
    canvas.width = Math.floor(width * dpr);
    canvas.height = Math.floor(height * dpr);
    const ctx = canvas.getContext('2d');
    ctx.scale(dpr, dpr);
    ctx.clearRect(0, 0, width, height);

    const now = Number(windowEndEpoch);
    const oldest = now - 86400;
    const valid = (points || []).map(p => ({
        timestamp: Number(p.timestamp) + 946684800,
        value: Number(p.voltage)
    })).filter(p => Number.isFinite(p.timestamp) && Number.isFinite(p.value) &&
                    p.timestamp >= oldest && p.timestamp <= now + 60)
      .sort((a, b) => a.timestamp - b.timestamp);

    const left = 42, right = width - 10, top = 12, bottom = height - 24;
    const plotWidth = right - left, plotHeight = bottom - top;
    ctx.font = '11px Arial';
    ctx.textAlign = 'right';
    ctx.textBaseline = 'middle';
    ctx.fillStyle = '#526879';
    for (let i = 0; i <= 4; i++) {
        const y = top + plotHeight * i / 4;
        const value = 4.5 - i * 0.3;
        ctx.strokeStyle = '#dce4e9';
        ctx.lineWidth = 1;
        ctx.beginPath(); ctx.moveTo(left, y); ctx.lineTo(right, y); ctx.stroke();
        ctx.fillText(value.toFixed(1), left - 7, y);
    }
    ctx.fillStyle = '#526879';
    ctx.textAlign = 'left';
    ctx.textBaseline = 'top';
    ctx.fillText(formatChartDateTime(oldest), left, bottom + 7);
    ctx.textAlign = 'right';
    ctx.fillText(formatChartDateTime(now), right, bottom + 7);

    if (!valid.length) {
        ctx.fillStyle = '#657887';
        ctx.font = '13px Arial';
        ctx.textAlign = 'center';
        ctx.fillText('Brak historii napięcia z ostatnich 24 godzin', width / 2, height / 2);
        return;
    }

    const xFor = t => left + Math.max(0, Math.min(1, (t - oldest) / 86400)) * plotWidth;
    const yFor = v => bottom - (Math.max(3.3, Math.min(4.5, v)) - 3.3) / 1.2 * plotHeight;
    ctx.strokeStyle = '#d18b22';
    ctx.lineWidth = 2;
    ctx.lineCap = 'round';
    ctx.lineJoin = 'round';
    for (let i = 1; i < valid.length; i++) {
        if (valid[i].timestamp - valid[i - 1].timestamp > 600) continue;
        ctx.beginPath();
        ctx.moveTo(xFor(valid[i - 1].timestamp), yFor(valid[i - 1].value));
        ctx.lineTo(xFor(valid[i].timestamp), yFor(valid[i].value));
        ctx.stroke();
    }
    valid.forEach(p => {
        ctx.beginPath(); ctx.arc(xFor(p.timestamp), yFor(p.value), 3, 0, Math.PI * 2);
        ctx.fillStyle = '#d18b22'; ctx.fill();
    });
}

async function loadBatteryChartData() {
    try {
        const response = await fetch(
            '/battery-history-data?daysBack=' + batteryChartDaysBack +
            '&tzOffset=' + getPhoneTimezoneOffset(),
            {cache:'no-store'}
        );
        if (!response.ok) throw new Error('HTTP ' + response.status);
        const data = await response.json();
        if (!data.success) throw new Error(data.message || 'Błąd odczytu historii');
        drawBatteryChart(data.history || [], Number(data.windowEnd) + 946684800);
    } catch (error) {
        console.error('Błąd odczytu historii napięcia:', error);
    }
}


async function loadWeatherChartData() {
    try {
        const response = await fetch(
            '/weather-chart-data?daysBack=' + weatherChartDaysBack +
            '&tzOffset=' + getPhoneTimezoneOffset(),
            {cache:'no-store'}
        );
        if (!response.ok) throw new Error('HTTP ' + response.status);
        const data = await response.json();
        if (!data.success) throw new Error(data.message || 'Błąd odczytu historii');
        const windowEnd = Number(data.windowEnd) + 946684800;
        drawChart('tempChart', 'tempRange', data.history || [], 'temperature', '#d93025', '°C', windowEnd);
        drawChart('humChart', 'humRange', data.history || [], 'humidity', '#1976d2', '%', windowEnd);
    } catch (error) {
        console.error('Błąd odczytu historii pogodowej:', error);
    }
}

async function loadWeatherData() {

    try {

        const response = await fetch(
            '/weather-data',
            {cache: 'no-store'}
        );

        if (!response.ok) {
            throw new Error('HTTP ' + response.status);
        }

        const data = await response.json();

        document.getElementById('temperature').innerHTML =
            data.measurementValid
                ? Number(data.temperature).toFixed(1) + '<span class="unit"> °C</span>'
                : '--.-<span class="unit"> °C</span>';

        document.getElementById('humidity').innerHTML =
            data.measurementValid
                ? Number(data.humidity).toFixed(1) + '<span class="unit"> %</span>'
                : '--.-<span class="unit"> %</span>';

        document.getElementById('tempStats').textContent =
            data.tempStatisticsValid
                ? Number(data.tempMin).toFixed(1) + ' / ' +
                  Number(data.tempMax).toFixed(1) + ' °C'
                : 'Brak danych';

        document.getElementById('humStats').textContent =
            data.humStatisticsValid
                ? Number(data.humMin).toFixed(1) + ' / ' +
                  Number(data.humMax).toFixed(1) + ' %'
                : 'Brak danych';

        document.getElementById('tempAverage').textContent =
            data.tempStatisticsValid ? Number(data.tempAverage).toFixed(1) + ' °C' : 'Brak danych';
        document.getElementById('humAverage').textContent =
            data.humStatisticsValid ? Number(data.humAverage).toFixed(1) + ' %' : 'Brak danych';

        const formatStatTime = value => value
            ? new Date(String(value).replace(' ', 'T') + 'Z').toLocaleString('pl-PL')
            : '--';
        document.getElementById('tempStatsTimes').textContent =
            data.tempStatisticsValid
                ? 'MIN: ' + formatStatTime(data.tempMinTime) + '\nMAX: ' + formatStatTime(data.tempMaxTime)
                : 'Brak danych';
        document.getElementById('humStatsTimes').textContent =
            data.humStatisticsValid
                ? 'MIN: ' + formatStatTime(data.humMinTime) + '\nMAX: ' + formatStatTime(data.humMaxTime)
                : 'Brak danych';

        document.getElementById('measurementStatus').textContent =
            data.measurementValid
                ? 'Ostatni pomiar: ' + data.lastUpdate
                : 'Brak aktualnego pomiaru';

        if (document.getElementById('results').classList.contains('active')) {
            await loadWeatherChartData();
        }

        document.getElementById('dataUpdated').textContent =
            'Dane odświeżono: ' + new Date().toLocaleTimeString('pl-PL');

    } catch (error) {

        document.getElementById('measurementStatus').textContent =
            'Błąd odczytu danych pomiarowych';

        console.log('Weather data error:', error);
    }
}

// ==========================================
// CZAS
// ==========================================

let espEpochMs = null;
let lastRequestRtt = 0;
let lastSyncEpoch = 0;
let lastSyncSource = 'UNKNOWN';

function formatLocal(date) {

    return date.toLocaleTimeString(
        'pl-PL',
        {
            hour:'2-digit',
            minute:'2-digit',
            second:'2-digit',
            hour12:false
        }
    );
}

function formatUTC(date) {

    return date.toLocaleTimeString(
        'pl-PL',
        {
            timeZone:'UTC',
            hour:'2-digit',
            minute:'2-digit',
            second:'2-digit',
            hour12:false
        }
    );
}

function formatDate(date, utc = false) {

    return date.toLocaleDateString(
        'pl-PL',
        {
            timeZone:utc ? 'UTC' : undefined,
            day:'2-digit',
            month:'2-digit',
            year:'numeric'
        }
    );
}

function updatePhoneClock() {

    const now = new Date();

    document.getElementById('phoneTime').textContent =
        formatLocal(now);

    document.getElementById('phoneDate').textContent =
        formatDate(now);

    document.getElementById('phoneLocal').textContent =
        formatLocal(now);

    document.getElementById('phoneUTC').textContent =
        formatUTC(now);
}

async function updateEspClock() {

    try {

        const requestStart = Date.now();

        const response = await fetch(
            '/time',
            {cache:'no-store'}
        );

        const requestEnd = Date.now();

        if (!response.ok) {
            throw new Error('HTTP error');
        }

        const data = await response.json();

        if (!data.valid) {
            throw new Error('RTC invalid');
        }

        espEpochMs = Date.UTC(
            data.year,
            data.month - 1,
            data.day,
            data.hour,
            data.minute,
            data.second
        );

        lastRequestRtt = requestEnd - requestStart;

        const espDate = new Date(espEpochMs);

        document.getElementById('espTime').textContent =
            formatLocal(espDate);

        document.getElementById('espDate').textContent =
            formatDate(espDate);

        document.getElementById('espLocal').textContent =
            formatLocal(espDate);

        document.getElementById('espUTC').textContent =
            formatUTC(espDate);

        updateDifference();

    } catch(error) {

        document.getElementById('espTime').textContent =
            '--:--:--';

        document.getElementById('espDate').textContent =
            'Brak poprawnego czasu RTC';

        espEpochMs = null;

        document.getElementById('difference').textContent =
            '-- s';

        document.getElementById('diffDescription').textContent =
            'Nie można odczytać RTC';
    }
}

function updateDifference() {

    if (espEpochMs === null) {
        return;
    }

    const estimatedEspTime =
        espEpochMs + lastRequestRtt / 2;

    const difference = Math.round(
        (Date.now() - estimatedEspTime) / 1000
    );

    document.getElementById('difference').textContent =
        (difference > 0 ? '+' : '') + difference + ' s';

    document.getElementById('diffDescription').textContent =
        difference > 0
            ? 'Telefon jest do przodu względem Inkplate'
            : difference < 0
                ? 'Inkplate jest do przodu względem telefonu'
                : 'Zegary są zgodne';
}

function updateLastSync() {

    const element = document.getElementById('lastSync');

    if (!lastSyncEpoch) {
        element.textContent = 'Nieznany';
        return;
    }

    const seconds = Math.max(
        0,
        Math.floor(Date.now() / 1000 - lastSyncEpoch)
    );

    const days = Math.floor(seconds / 86400);
    const months = Math.floor(days / 30);

    let result = '';

    if (seconds < 3600) {

        result =
            Math.floor(seconds / 60) + ' min ' +
            (seconds % 60) + ' s';

    } else if (seconds < 86400) {

        result =
            Math.floor(seconds / 3600) + ' godz. ' +
            Math.floor((seconds % 3600) / 60) + ' min';

    } else if (days < 30) {

        result =
            days + ' ' +
            (days === 1 ? 'dzień' : 'dni') + ' ' +
            Math.floor((seconds % 86400) / 3600) + ' godz.';

    } else {

        result =
            months + ' mies. ' +
            (days % 30) + ' dni';
    }

    element.textContent = result;
}

async function loadSyncHistory() {
    const container = document.getElementById('syncHistory');
    if (!container) return;
    try {
        const response = await fetch('/sync-history', {cache:'no-store'});
        if (!response.ok) throw new Error('HTTP error');
        const data = await response.json();
        if (!data.success || !data.entries || data.entries.length === 0) {
            container.innerHTML = '<div class="status">Brak zapisanych prób synchronizacji.</div>';
            return;
        }
        container.innerHTML = data.entries.map(item => {
            const date = item.timestamp ? new Date(item.timestamp * 1000).toLocaleString('pl-PL') : 'Data RTC niedostępna';
            const source = item.source === 'NTP' ? 'NTP' : 'USER';
            const result = item.result === 'FAILED' ? 'BŁĄD' : (item.result === 'NO_ADJUSTMENT' ? 'SUKCES — bez korekty' : 'SUKCES — skorygowano');
            const diff = item.difference === null ? '—' : (item.difference > 0 ? '+' : '') + item.difference + ' s';
            return `<div class="item"><strong>${date}</strong><br>Źródło: ${source}<br>Różnica przed korektą: ${diff}<br>Wynik: ${result}<br>${item.details}</div>`;
        }).join('<hr style="border:0;border-top:1px solid #e2e8ed;margin:10px 0;">');
    } catch (error) {
        container.innerHTML = '<div class="status">Nie udało się odczytać historii synchronizacji.</div>';
    }
}

async function loadLastSync() {

    const element = document.getElementById('lastSync');

    try {

        const response = await fetch(
            '/last-update',
            {cache:'no-store'}
        );

        if (!response.ok) {
            throw new Error('HTTP error');
        }

        const data = await response.json();

        if (!data.success || !data.timestamp) {

            lastSyncEpoch = 0;

            element.textContent = 'Nieznany';

            document.getElementById('lastSyncDate').textContent =
                'Ostatnia synchronizacja: brak danych';

            document.getElementById('lastSyncSource').textContent =
                'Źródło: nieznane';

            return;
        }

        const parts = data.timestamp.match(
            /^(\d{4})-(\d{2})-(\d{2}) (\d{2}):(\d{2}):(\d{2})$/
        );

        if (!parts) {
            throw new Error('Nieprawidłowy format daty');
        }

        lastSyncEpoch = Math.floor(
            Date.UTC(
                Number(parts[1]),
                Number(parts[2])-1,
                Number(parts[3]),
                Number(parts[4]),
                Number(parts[5]),
                Number(parts[6])
            ) / 1000
        );

        lastSyncSource = data.source || 'UNKNOWN';

        const syncDate = new Date(lastSyncEpoch * 1000);

        document.getElementById('lastSyncDate').textContent =
            'Ostatnia synchronizacja: ' +
            syncDate.toLocaleString('pl-PL');

        document.getElementById('lastSyncSource').textContent =
            'Źródło: ' + lastSyncSource;

        updateLastSync();

    } catch(error) {

        console.log(
            'Błąd odczytu ostatniej synchronizacji:',
            error
        );

        element.textContent = 'Brak danych';
    }
}

// ==========================================
// LISTA PLIKÓW HISTORII
// ==========================================

function formatFileSize(bytes) {

    if (bytes < 1024) {
        return bytes + ' B';
    }

    if (bytes < 1024 * 1024) {
        return (bytes / 1024).toFixed(1) + ' KB';
    }

    return (bytes / (1024 * 1024)).toFixed(2) + ' MB';
}

async function loadHistoryFiles() {

    const container = document.getElementById('historyFiles');

    container.textContent = 'Odczytywanie listy plików...';

    try {

        const response = await fetch(
            '/history-files',
            {cache: 'no-store'}
        );

        if (!response.ok) {
            throw new Error('HTTP ' + response.status);
        }

        const data = await response.json();

        if (!data.success) {
            throw new Error(data.message || 'Błąd odczytu listy');
        }

        container.replaceChildren();

        if (!data.files || data.files.length === 0) {

            const empty = document.createElement('div');

            empty.className = 'status';
            empty.textContent =
                'Brak plików historii CSV na karcie SD.';

            container.appendChild(empty);

            return;
        }

        data.files.forEach(file => {

            const row = document.createElement('div');
            row.className = 'history-file';

            const info = document.createElement('div');
            info.className = 'history-name';

            const name = document.createElement('div');
            name.textContent = file.name;

            const size = document.createElement('div');
            size.className = 'history-size';
            size.textContent = formatFileSize(Number(file.size) || 0);

            info.appendChild(name);
            info.appendChild(size);

            const link = document.createElement('a');

            link.className = 'download-button';
            link.textContent = 'Pobierz';

            link.href =
                '/download-history?file=' +
                encodeURIComponent(file.name);

            link.setAttribute('download', file.name);

            row.appendChild(info);
            row.appendChild(link);

            container.appendChild(row);
        });

    } catch (error) {

        container.textContent =
            'Błąd odczytu plików: ' + error.message;
    }
}

// ==========================================
// KASOWANIE HISTORII
// ==========================================

async function clearHistory() {

    if (!window.confirm(
        'Czy na pewno usunąć pliki pomiarowe Measurements_YYYY-MM.csv? ' +
        'Historia napięcia akumulatora i inne pliki pozostaną bez zmian.'
    )) {
        return;
    }

    const button =
        document.getElementById('clearHistoryButton');

    const status =
        document.getElementById('clearHistoryStatus');

    button.disabled = true;

    status.textContent = 'Usuwanie plików CSV...';

    try {

        const response = await fetch(
            '/clear-history',
            {method: 'POST'}
        );

        const result = await response.json();

        if (!response.ok || !result.success) {
            throw new Error(
                result.message || 'Nie udało się usunąć historii'
            );
        }

        status.textContent =
            'Historia została usunięta. Nowe pomiary będą zapisywane od początku.';

        await loadWeatherData();
        await loadHistoryFiles();

    } catch (error) {

        status.textContent =
            'Błąd kasowania: ' + error.message;

    } finally {

        button.disabled = false;
    }
}

// ==========================================
// RECZNA SYNCHRONIZACJA CZASU
// ==========================================

async function synchronizeTime() {

    const button =
        document.getElementById('syncButton');

    const status =
        document.getElementById('syncStatus');

    button.disabled = true;

    status.textContent = 'Synchronizowanie...';

    try {

        const phoneEpochMs = Date.now();

        const response = await fetch('/sync', {

            method:'POST',

            headers:{
                'Content-Type':'application/x-www-form-urlencoded'
            },

            body:'epochMs=' + phoneEpochMs
        });

        const result = await response.json();

        if (!response.ok || !result.success) {
            throw new Error(
                result.message || 'Błąd synchronizacji'
            );
        }

        status.textContent = result.storageSaved
            ? 'Czas RTC ustawiony. Zapisano również na SD.'
            : 'Czas RTC ustawiony, ale zapis na SD się nie powiódł.';

        await loadLastSync();
loadSyncHistory();
        await updateEspClock();

    } catch(error) {

        status.textContent =
            'Błąd: ' + error.message;

    } finally {

        button.disabled = false;
    }
}

// ==========================================
// ZASILANIE - NAPIĘCIE AKUMULATORA
// ==========================================

async function loadBatteryData() {

    const voltageElement =
        document.getElementById('batteryVoltage');

    const statusElement =
        document.getElementById('batteryStatus');

    try {

        const response = await fetch(
            '/battery',
            {cache: 'no-store'}
        );

        if (!response.ok) {
            throw new Error('HTTP ' + response.status);
        }

        const data = await response.json();

        if (!data.success) {
            throw new Error(
                data.message || 'Nie udało się odczytać napięcia'
            );
        }

        voltageElement.innerHTML =
            Number(data.voltage).toFixed(2) +
            '<span class="unit"> V</span>';

        statusElement.textContent =
            'Ostatni odczyt: ' +
            new Date().toLocaleTimeString('pl-PL');

    } catch (error) {

        voltageElement.innerHTML =
            '--.--<span class="unit"> V</span>';

        statusElement.textContent =
            'Błąd odczytu napięcia akumulatora';

        console.log('Battery error:', error);
    }
}


// ==========================================
// HISTORIA NAPIĘCIA AKUMULATORA
// ==========================================

async function loadBatteryHistoryFiles() {
    const container = document.getElementById('batteryHistoryFiles');
    container.textContent = 'Odczytywanie listy plików...';

    try {
        const response = await fetch('/battery-history-files', {cache:'no-store'});
        if (!response.ok) throw new Error('HTTP ' + response.status);
        const data = await response.json();
        if (!data.success) throw new Error(data.message || 'Błąd odczytu');

        container.replaceChildren();
        if (!data.files || data.files.length === 0) {
            const empty = document.createElement('div');
            empty.className = 'status';
            empty.textContent = 'Brak zapisanej historii napięcia.';
            container.appendChild(empty);
            return;
        }

        data.files.forEach(file => {
            const row = document.createElement('div');
            row.className = 'history-file';
            const info = document.createElement('div');
            info.className = 'history-name';
            const name = document.createElement('div');
            name.textContent = file.name;
            const size = document.createElement('div');
            size.className = 'history-size';
            size.textContent = formatFileSize(Number(file.size) || 0);
            info.appendChild(name);
            info.appendChild(size);

            const link = document.createElement('a');
            link.className = 'download-button';
            link.textContent = 'Pobierz';
            link.href = '/download-battery-history?file=' + encodeURIComponent(file.name);
            link.setAttribute('download', file.name);

            row.appendChild(info);
            row.appendChild(link);
            container.appendChild(row);
        });
    } catch (error) {
        container.textContent = 'Błąd odczytu historii: ' + error.message;
    }
}

async function clearBatteryHistory() {
    if (!window.confirm(
        'Czy na pewno usunąć wszystkie pliki historii napięcia akumulatora? ' +
        'Nie można cofnąć tej operacji.'
    )) return;

    const button = document.getElementById('clearBatteryHistoryButton');
    const status = document.getElementById('clearBatteryHistoryStatus');
    button.disabled = true;
    status.textContent = 'Usuwanie historii napięcia...';

    try {
        const response = await fetch('/clear-battery-history', {method:'POST'});
        const result = await response.json();
        if (!response.ok || !result.success) {
            throw new Error(result.message || 'Nie udało się usunąć historii');
        }
        status.textContent = 'Historia napięcia została usunięta.';
        await loadBatteryHistoryFiles();
    } catch (error) {
        status.textContent = 'Błąd kasowania: ' + error.message;
    } finally {
        button.disabled = false;
    }
}

// ==========================================
// PRZESYŁANIE PLIKÓW NA KARTĘ SD
// ==========================================

function uploadSelectedFile() {
    const input = document.getElementById('uploadFile');
    const button = document.getElementById('uploadButton');
    const progress = document.getElementById('uploadProgress');
    const status = document.getElementById('uploadStatus');
    const file = input.files && input.files[0];

    if (!file) {
        status.textContent = 'Najpierw wybierz plik.';
        return;
    }
    if (file.size > 1024 * 1024) {
        status.textContent = 'Plik jest większy niż 1 MB.';
        return;
    }

    const formData = new FormData();
    formData.append('file', file, file.name);

    const xhr = new XMLHttpRequest();
    button.disabled = true;
    progress.style.display = 'block';
    progress.value = 0;
    status.textContent = 'Przesyłanie pliku...';

    xhr.upload.addEventListener('progress', event => {
        if (event.lengthComputable) {
            progress.value = Math.round(event.loaded * 100 / event.total);
        }
    });

    xhr.onload = () => {
        button.disabled = false;
        try {
            const result = JSON.parse(xhr.responseText);
            if (xhr.status >= 200 && xhr.status < 300 && result.success) {
                status.textContent = 'Plik zapisany na karcie SD: ' + result.file;
                input.value = '';
                progress.value = 100;
            } else {
                throw new Error(result.message || 'Błąd zapisu pliku');
            }
        } catch (error) {
            status.textContent = 'Błąd przesyłania: ' + error.message;
        }
    };

    xhr.onerror = () => {
        button.disabled = false;
        status.textContent = 'Błąd połączenia podczas przesyłania.';
    };

    xhr.open('POST', '/upload', true);
    xhr.send(formData);
}

// ==========================================
// START STRONY
// ==========================================

updatePhoneClock();
updateEspClock();
loadLastSync();
loadWeatherData();

setInterval(updatePhoneClock, 250);
setInterval(updateEspClock, 1000);
setInterval(updateLastSync, 1000);
setInterval(loadLastSync, 30000);
setInterval(loadSyncHistory, 30000);
setInterval(loadWeatherData, 30000);

setInterval(() => {

    const powerPanel =
        document.getElementById('power');

    if (powerPanel.classList.contains('active')) {
        loadBatteryData();
    }

}, 10000);

setInterval(() => {
    const powerPanel = document.getElementById('power');
    if (powerPanel.classList.contains('active')) {
        loadBatteryChartData();
    }
}, 30000);

window.addEventListener(
    'resize',
    () => loadWeatherData()
);

</script>
</body>
</html>
)rawliteral";

    server.send(
        200,
        "text/html; charset=utf-8",
        html
    );
}

// ==========================================
// API - DANE POMIAROWE I HISTORIA 24H
// ==========================================

static void handleWeatherData() {

    if (weatherData == nullptr) {

        server.send(
            500,
            "application/json",
            "{\"error\":\"Dane niedostepne\"}"
        );

        return;
    }

    WeatherData& data = *weatherData;

    uint32_t unixTimestamp = 0;
    int64_t now2000 = 0;

    if (
        rtcDisplay != nullptr &&
        getUtcTimestamp(*rtcDisplay, unixTimestamp)
    ) {
        now2000 =
            static_cast<int64_t>(unixTimestamp) -
            946684800LL;
    }

    String json;
    json.reserve(12000);

    json = "{";

    json += "\"measurementValid\":";
    json += data.measurementValid ? "true" : "false";

    json += ",\"temperature\":";
    json += String(data.temperature, 1);

    json += ",\"humidity\":";
    json += String(data.humidity, 1);

    json += ",\"tempStatisticsValid\":";
    json += data.tempStatisticsValid ? "true" : "false";

    json += ",\"tempMin\":";
    json += String(data.tempMin, 1);

    json += ",\"tempMax\":";
    json += String(data.tempMax, 1);

    json += ",\"tempAverage\":";
    json += String(data.tempAverage, 2);
    json += ",\"tempMinTime\":\"";
    json += data.tempMinTime;
    json += "\",\"tempMaxTime\":\"";
    json += data.tempMaxTime;
    json += "\"";

    json += ",\"humStatisticsValid\":";
    json += data.humStatisticsValid ? "true" : "false";

    json += ",\"humMin\":";
    json += String(data.humMin, 1);

    json += ",\"humMax\":";
    json += String(data.humMax, 1);

    json += ",\"humAverage\":";
    json += String(data.humAverage, 2);
    json += ",\"humMinTime\":\"";
    json += data.humMinTime;
    json += "\",\"humMaxTime\":\"";
    json += data.humMaxTime;
    json += "\"";

    json += ",\"lastUpdate\":\"";
    json += data.lastUpdate;
    json += "\",\"history\":[";

    bool first = true;

    int count = data.historyCount;

    if (count < 0) count = 0;
    if (count > MAX_HISTORY_COUNT) count = MAX_HISTORY_COUNT;

    for (int i = 0; i < count; ++i) {

        int64_t timestamp = data.historyTimestamp[i];
        int64_t age = now2000 - timestamp;

        if (
            now2000 == 0 ||
            age < 0 ||
            age >= 86400LL
        ) {
            continue;
        }

        bool tempValid =
            isfinite(data.tempHistory[i]) &&
            data.tempHistory[i] >= -40.0f &&
            data.tempHistory[i] <= 125.0f;

        bool humValid =
            isfinite(data.humHistory[i]) &&
            data.humHistory[i] >= 0.0f &&
            data.humHistory[i] <= 100.0f;

        if (!tempValid && !humValid) {
            continue;
        }

        if (!first) {
            json += ",";
        }

        first = false;

        json += "{\"timestamp\":";

        json += String(
            static_cast<unsigned long>(timestamp)
        );

        json += ",\"temperature\":";

        json += tempValid
            ? String(data.tempHistory[i], 1)
            : "null";

        json += ",\"humidity\":";

        json += humValid
            ? String(data.humHistory[i], 1)
            : "null";

        json += "}";
    }

    json += "]}";

    server.sendHeader("Cache-Control", "no-store");

    server.send(
        200,
        "application/json",
        json
    );
}

// ==========================================
// API - ODCZYT OSTATNIEJ SYNCHRONIZACJI
// ==========================================

static void handleSyncHistory() {
    String json = "{\"success\":true,\"entries\":[";
    uint8_t count = getSyncHistoryCount();
    for (uint8_t i = 0; i < count; ++i) {
        SyncHistoryEntry entry;
        if (!getSyncHistoryEntry(i, entry)) continue;
        if (i > 0) json += ",";
        const char* source = entry.source == SYNC_SOURCE_NTP ? "NTP" : "USER";
        const char* result = entry.result == SYNC_RESULT_FAILED ? "FAILED" :
            (entry.result == SYNC_RESULT_NO_ADJUSTMENT ? "NO_ADJUSTMENT" : "SUCCESS");
        json += "{\"timestamp\":" + String(entry.timestampUtc) +
                ",\"source\":\"" + source + "\",\"result\":\"" + result +
                "\",\"difference\":" + String(entry.differenceSeconds) +
                ",\"details\":\"" + String(entry.details) + "\"}";
    }
    json += "]}";
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", json);
}

static void handleLastUpdate() {

    char buffer[128];

    if (!readLastTimeUpdate(buffer, sizeof(buffer))) {

        server.send(
            200,
            "application/json",
            "{\"success\":false}"
        );

        return;
    }

    String contents = String(buffer);

    int timestampStart =
        contents.indexOf("LastTimeUpdate_UTC=");

    int sourceStart =
        contents.indexOf("Source=");

    if (timestampStart < 0 || sourceStart < 0) {

        server.send(
            200,
            "application/json",
            "{\"success\":false}"
        );

        return;
    }

    timestampStart += strlen("LastTimeUpdate_UTC=");
    sourceStart += strlen("Source=");

    int timestampEnd =
        contents.indexOf('\n', timestampStart);

    int sourceEnd =
        contents.indexOf('\n', sourceStart);

    if (timestampEnd < 0) {
        timestampEnd = contents.length();
    }

    if (sourceEnd < 0) {
        sourceEnd = contents.length();
    }

    String timestamp = contents.substring(
        timestampStart,
        timestampEnd
    );

    String source = contents.substring(
        sourceStart,
        sourceEnd
    );

    String json = "{";

    json += "\"success\":true,";
    json += "\"timestamp\":\"" + timestamp + "\",";
    json += "\"source\":\"" + source + "\"";

    json += "}";

    server.sendHeader("Cache-Control", "no-store");

    server.send(
        200,
        "application/json",
        json
    );
}


// ==========================================
// API - HISTORIA POGODOWA DLA OKNA 24H
// ==========================================

static int64_t webDateTimeToSeconds2000(const RtcDateTime& dt) {
    int64_t year = dt.year;
    int64_t days = 365LL * (year - 2000LL);
    days += (year - 1) / 4 - 1999 / 4;
    days -= (year - 1) / 100 - 1999 / 100;
    days += (year - 1) / 400 - 1999 / 400;
    static const uint16_t beforeMonth[] = {0,31,59,90,120,151,181,212,243,273,304,334};
    days += beforeMonth[dt.month - 1];
    bool leap = ((dt.year % 4 == 0 && dt.year % 100 != 0) || (dt.year % 400 == 0));
    if (dt.month > 2 && leap) days++;
    days += dt.day - 1;
    return days * 86400LL + (int64_t)dt.hour * 3600LL + (int64_t)dt.minute * 60LL + dt.second;
}

struct WeatherChartJsonContext {
    String* json;
    bool first;
};

static void appendWeatherChartRecord(const RtcDateTime& dt, float temperature, float humidity, void* context) {
    WeatherChartJsonContext* output = static_cast<WeatherChartJsonContext*>(context);
    if (output == nullptr || output->json == nullptr) return;
    if (!output->first) *(output->json) += ",";
    output->first = false;
    String& json = *(output->json);
    json += "{\"timestamp\":";
    json += String((unsigned long)webDateTimeToSeconds2000(dt));
    json += ",\"temperature\":";
    json += isfinite(temperature) ? String(temperature, 1) : "null";
    json += ",\"humidity\":";
    json += isfinite(humidity) ? String(humidity, 1) : "null";
    json += "}";
}

static void handleWeatherChartData() {
    if (rtcDisplay == nullptr) {
        server.send(500, "application/json", "{\"success\":false,\"message\":\"RTC niedostępny\"}");
        return;
    }
    int daysBack = server.hasArg("daysBack") ? server.arg("daysBack").toInt() : 0;
    if (daysBack < 0) daysBack = 0;
    if (daysBack > 3650) daysBack = 3650;
    uint32_t unixNow = 0;
    if (!getUtcTimestamp(*rtcDisplay, unixNow)) {
        server.send(500, "application/json", "{\"success\":false,\"message\":\"Nie można odczytać czasu RTC\"}");
        return;
    }
    int64_t now2000 = (int64_t)unixNow - 946684800LL;
    int tzOffsetMinutes = server.hasArg("tzOffset") ? server.arg("tzOffset").toInt() : 0;
    if (tzOffsetMinutes < -840 || tzOffsetMinutes > 840) tzOffsetMinutes = 0;

    int64_t endSeconds;
    int64_t startSeconds;
    if (daysBack == 0) {
        // Bieżący widok: ruchome ostatnie 24 godziny.
        endSeconds = now2000;
        startSeconds = endSeconds - 86400LL;
    } else {
        // Starsze widoki: pełne doby kalendarzowe według strefy telefonu.
        int64_t localNow = now2000 - (int64_t)tzOffsetMinutes * 60LL;
        int64_t localMidnight = (localNow / 86400LL) * 86400LL;
        endSeconds = localMidnight + (int64_t)tzOffsetMinutes * 60LL
                     - (int64_t)(daysBack - 1) * 86400LL;
        startSeconds = endSeconds - 86400LL;
    }
    String json;
    json.reserve(16000);
    json = "{\"success\":true,\"windowEnd\":";
    json += String((unsigned long)endSeconds);
    json += ",\"history\":[";
    WeatherChartJsonContext context{&json, true};
    bool ok = forEachWeatherRecordInRange(startSeconds, endSeconds, appendWeatherChartRecord, &context);
    json += "]}";
    if (!ok) {
        server.send(500, "application/json", "{\"success\":false,\"message\":\"Błąd odczytu karty SD\"}");
        return;
    }
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", json);
}

struct BatteryChartJsonContext {
    String* json;
    bool first;
};

static void appendBatteryChartRecord(const RtcDateTime& dt, float voltage, void* context) {
    BatteryChartJsonContext* output = static_cast<BatteryChartJsonContext*>(context);
    if (output == nullptr || output->json == nullptr) return;
    if (!output->first) *(output->json) += ",";
    output->first = false;
    String& json = *(output->json);
    json += "{\"timestamp\":";
    json += String((unsigned long)webDateTimeToSeconds2000(dt));
    json += ",\"voltage\":";
    json += String(voltage, 3);
    json += "}";
}

static void handleBatteryHistoryData() {
    if (rtcDisplay == nullptr) {
        server.send(500, "application/json", "{\"success\":false,\"message\":\"RTC niedostępny\"}");
        return;
    }
    uint32_t unixNow = 0;
    if (!getUtcTimestamp(*rtcDisplay, unixNow)) {
        server.send(500, "application/json", "{\"success\":false,\"message\":\"Nie można odczytać czasu RTC\"}");
        return;
    }
    int64_t now2000 = (int64_t)unixNow - 946684800LL;
    int daysBack = server.hasArg("daysBack") ? server.arg("daysBack").toInt() : 0;
    if (daysBack < 0) daysBack = 0;
    if (daysBack > 3650) daysBack = 3650;
    int tzOffsetMinutes = server.hasArg("tzOffset") ? server.arg("tzOffset").toInt() : 0;
    if (tzOffsetMinutes < -840 || tzOffsetMinutes > 840) tzOffsetMinutes = 0;

    int64_t endSeconds;
    int64_t startSeconds;
    if (daysBack == 0) {
        endSeconds = now2000;
        startSeconds = endSeconds - 86400LL;
    } else {
        int64_t localNow = now2000 - (int64_t)tzOffsetMinutes * 60LL;
        int64_t localMidnight = (localNow / 86400LL) * 86400LL;
        endSeconds = localMidnight + (int64_t)tzOffsetMinutes * 60LL
                     - (int64_t)(daysBack - 1) * 86400LL;
        startSeconds = endSeconds - 86400LL;
    }

    String json;
    json.reserve(6000);
    json = "{\"success\":true,\"windowEnd\":";
    json += String((unsigned long)endSeconds);
    json += ",\"history\":[";
    BatteryChartJsonContext context{&json, true};
    bool ok = forEachBatteryVoltageRecordInRange(startSeconds, endSeconds, appendBatteryChartRecord, &context);
    json += "]}";
    if (!ok) {
        server.send(500, "application/json", "{\"success\":false,\"message\":\"Błąd odczytu historii napięcia\"}");
        return;
    }
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", json);
}

// ==========================================
// API - ODCZYT NAPIĘCIA AKUMULATORA
// ==========================================

static void handleBatteryVoltage() {

    if (rtcDisplay == nullptr) {

        server.send(
            500,
            "application/json",
            "{\"success\":false,\"message\":\"Inkplate niedostępny\"}"
        );

        return;
    }

    double samples[10];
    for (int i = 0; i < 10; ++i) {
        samples[i] = rtcDisplay->readBattery();
        if (i < 9) delay(100);
    }
    double minValue = samples[0], maxValue = samples[0], sum = 0.0;
    for (int i = 0; i < 10; ++i) {
        if (!isfinite(samples[i]) || samples[i] <= 0.0 || samples[i] > 6.0) {
            server.send(500, "application/json", "{\"success\":false,\"message\":\"Nieprawidłowy odczyt napięcia\"}");
            return;
        }
        if (samples[i] < minValue) minValue = samples[i];
        if (samples[i] > maxValue) maxValue = samples[i];
        sum += samples[i];
    }
    double voltage = (sum - minValue - maxValue) / 8.0;

    if (
        !isfinite(voltage) ||
        voltage <= 0.0 ||
        voltage > 6.0
    ) {

        server.send(
            500,
            "application/json",
            "{\"success\":false,\"message\":\"Nieprawidłowy odczyt napięcia\"}"
        );

        return;
    }

    String json = "{\"success\":true,\"voltage\":";

    json += String(voltage, 3);

    json += "}";

    server.sendHeader("Cache-Control", "no-store");

    server.send(
        200,
        "application/json",
        json
    );
}

// ==========================================
// API - ODCZYT RTC
// ==========================================

static void handleRtcTime() {

    if (rtcDisplay == nullptr) {

        server.send(
            500,
            "application/json",
            "{\"valid\":false}"
        );

        return;
    }

    RtcDateTime now;

    bool valid = readRtcDateTime(
        *rtcDisplay,
        now
    );

    String json = "{";

    json += "\"valid\":";
    json += valid ? "true" : "false";

    if (valid) {

        json += ",\"year\":";
        json += String(now.year);

        json += ",\"month\":";
        json += String(now.month);

        json += ",\"day\":";
        json += String(now.day);

        json += ",\"hour\":";
        json += String(now.hour);

        json += ",\"minute\":";
        json += String(now.minute);

        json += ",\"second\":";
        json += String(now.second);
    }

    json += "}";

    server.sendHeader("Cache-Control", "no-store");

    server.send(
        200,
        "application/json",
        json
    );
}

// ==========================================
// API - RECZNA SYNCHRONIZACJA RTC
// ==========================================

static void handleSyncTime() {

    if (rtcDisplay == nullptr) {

        server.send(
            500,
            "application/json",
            "{\"success\":false,\"message\":\"RTC niedostępne\"}"
        );

        return;
    }

    uint32_t rtcBeforeSync = 0;
    getUtcTimestamp(*rtcDisplay, rtcBeforeSync);

    if (!server.hasArg("epochMs")) {
        addSyncHistoryEntry(rtcBeforeSync, SYNC_SOURCE_USER, 0, SYNC_RESULT_FAILED, "Brak czasu telefonu");

        server.send(
            400,
            "application/json",
            "{\"success\":false,\"message\":\"Brak czasu telefonu\"}"
        );

        return;
    }

    String epochString = server.arg("epochMs");

    char* endPointer = nullptr;

    unsigned long long epochMs =
        strtoull(epochString.c_str(), &endPointer, 10);

    if (
        endPointer == epochString.c_str() ||
        *endPointer != '\0' ||
        epochMs == 0
    ) {
        addSyncHistoryEntry(rtcBeforeSync, SYNC_SOURCE_USER, 0, SYNC_RESULT_FAILED, "Nieprawidłowy format czasu");
        server.send(
            400,
            "application/json",
            "{\"success\":false,\"message\":\"Nieprawidłowy format czasu\"}"
        );

        return;
    }

    uint64_t epochSeconds = epochMs / 1000ULL;

    time_t timestamp = static_cast<time_t>(epochSeconds);

    struct tm utcTime;

    if (gmtime_r(&timestamp, &utcTime) == nullptr) {
        addSyncHistoryEntry(rtcBeforeSync, SYNC_SOURCE_USER, 0, SYNC_RESULT_FAILED, "Nie można przeliczyć czasu UTC");
        server.send(
            400,
            "application/json",
            "{\"success\":false,\"message\":\"Nie można przeliczyć czasu UTC\"}"
        );

        return;
    }

    RtcDateTime newTime;

    newTime.year = utcTime.tm_year + 1900;
    newTime.month = utcTime.tm_mon + 1;
    newTime.day = utcTime.tm_mday;

    newTime.hour = utcTime.tm_hour;
    newTime.minute = utcTime.tm_min;
    newTime.second = utcTime.tm_sec;

    newTime.weekday = utcTime.tm_wday;

    // Ustawienie RTC.

    bool success = setRtcDateTime(
        *rtcDisplay,
        newTime
    );

    if (!success) {
        addSyncHistoryEntry(rtcBeforeSync, SYNC_SOURCE_USER, 0, SYNC_RESULT_FAILED, "Nie udało się ustawić RTC");
        server.send(
            400,
            "application/json",
            "{\"success\":false,\"message\":\"Nie udało się ustawić RTC\"}"
        );

        return;
    }

    // Zapis ostatniej synchronizacji na karcie SD.

    bool storageSuccess = saveLastTimeUpdate(
        newTime,
        "MANUAL"
    );

    uint32_t newTimestamp = 0;
    getUtcTimestamp(*rtcDisplay, newTimestamp);
    int32_t manualDifference = rtcBeforeSync
        ? static_cast<int32_t>(static_cast<int64_t>(epochSeconds) - rtcBeforeSync)
        : 0;
    addSyncHistoryEntry(newTimestamp, SYNC_SOURCE_USER, manualDifference,
        SYNC_RESULT_SUCCESS, "Czas RTC ustawiony z telefonu");

    Serial.println();
    Serial.println("===== RECZNA SYNCHRONIZACJA RTC =====");

    printRtcDateTime(*rtcDisplay);

    if (storageSuccess) {
        Serial.println("WEB: LastTimeUpdate zapisany na SD");
    }
    else {
        Serial.println("WEB: BLAD zapisu LastTimeUpdate na SD");
    }

    // Natychmiastowe pełne odświeżenie ekranu.

    drawClockScreen(*rtcDisplay, newTime);

    String json = "{";

    json += "\"success\":true,";
    json += "\"storageSaved\":";
    json += storageSuccess ? "true" : "false";
    json += ",\"message\":\"RTC ustawiony\"";

    json += "}";

    server.send(
        200,
        "application/json",
        json
    );
}

// ==========================================
// DIAGNOSTYKA KARTY SD
// ==========================================

static void handleClearHistory() {

    if (weatherData == nullptr) {

        server.send(
            500,
            "application/json",
            "{\"success\":false,\"message\":\"Brak danych zegara\"}"
        );

        return;
    }

    if (!clearWeatherHistory(*weatherData)) {

        server.send(
            500,
            "application/json",
            "{\"success\":false,\"message\":\"Kasowanie nie powiodło się. Sprawdź kartę SD i pliki CSV.\"}"
        );

        return;
    }

    // Aktualizujemy kopię danych używaną przez ekran Inkplate
    // i od razu przerysowujemy cały ekran.

    setDisplayWeatherData(*weatherData);

    bool displayUpdated = false;

    RtcDateTime now;

    if (
        rtcDisplay != nullptr &&
        readRtcDateTime(*rtcDisplay, now)
    ) {

        drawClockScreen(*rtcDisplay, now);

        displayUpdated = true;
    }

    String json = "{\"success\":true,\"displayUpdated\":";

    json += displayUpdated ? "true" : "false";

    json += ",\"message\":\"Historia wyczyszczona\"}";

    server.send(
        200,
        "application/json",
        json
    );
}

static void handleStorageDiagnostics() {

    String html;
    html.reserve(4000);

    html += R"rawliteral(
<!DOCTYPE html>
<html lang="pl">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>InkplateClock - diagnostyka SD</title>

<style>
body {
    font-family: Arial, sans-serif;
    background: #edf1f5;
    padding: 15px;
    color: #263746;
}

.box {
    background: white;
    padding: 18px;
    border-radius: 12px;
    max-width: 600px;
    margin: auto;
}

pre {
    background: #f1f4f6;
    padding: 12px;
    white-space: pre-wrap;
    overflow-wrap: anywhere;
}

h2 {
    color: #245b85;
}

a {
    color: #245b85;
}
</style>
</head>

<body>
<div class="box">

<h2>InkplateClock - diagnostyka SD</h2>
)rawliteral";

    html += "<p>Status karty: ";

    html += isStorageReady()
        ? "GOTOWA"
        : "NIEDOSTEPNA";

    html += "</p>";

    char buffer[256];

    html += "<h2>Ostatnia synchronizacja</h2>";

    if (readLastTimeUpdate(buffer, sizeof(buffer))) {

        html += "<pre>";
        html += buffer;
        html += "</pre>";

    }
    else {

        html += "<p>Brak danych lub blad odczytu.</p>";

    }

    html += "<h2>Historia pomiarow</h2>";

    html += "<p>";
    html += "Obsluga historii temperatury i wilgotnosci ";
    html += "zostanie dodana w kolejnym etapie.";
    html += "</p>";

    html += "<p>";
    html += "Docelowo tutaj bedzie mozna sprawdzic ";
    html += "pliki historii i dane wykorzystywane przez wykresy.";
    html += "</p>";

    html += "<p><a href='/'>Powrot do strony glownej</a></p>";

    html += "</div></body></html>";

    server.send(
        200,
        "text/html; charset=utf-8",
        html
    );
}

// ==========================================
// NIE ZNALEZIONO STRONY
// ==========================================


// ==========================================
// PRZESYŁANIE PLIKÓW NA KARTĘ SD
// ==========================================

static bool isSafeUploadName(const String &name) {
    if (name.length() == 0 || name.length() > 63) return false;
    if (name.indexOf('/') >= 0 || name.indexOf('\\') >= 0) return false;

    for (size_t i = 0; i < name.length(); ++i) {
        char c = name[i];
        bool allowed =
            (c >= 'a' && c <= 'z') ||
            (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') ||
            c == '.' || c == '_' || c == '-';
        if (!allowed) return false;
    }

    String lower = name;
    lower.toLowerCase();
    // Dopuszczamy dowolne rozszerzenie; nazwa nadal podlega walidacji znaków.\n\n    // Pliki pomiarowe są zarezerwowane dla StorageManager.
    if (name.startsWith("Measurements_") ||
        name.startsWith("Battery_")) return false;

    return true;
}

static void handleFileUpload() {
    HTTPUpload& upload = server.upload();

    if (upload.status == UPLOAD_FILE_START) {
        uploadInProgress = true;
        uploadFailed = false;
        uploadFileCreated = false;
        uploadBytesWritten = 0;
        uploadPath[0] = '\0';
        uploadError[0] = '\0';

        if (rtcDisplay == nullptr || rtcDisplay->sdCardInit() == 0) {
            uploadFailed = true;
            strncpy(uploadError, "Karta SD niedostępna", sizeof(uploadError)-1);
            return;
        }

        String fileName = upload.filename;
        if (!isSafeUploadName(fileName)) {
            uploadFailed = true;
            strncpy(uploadError, "Nieprawidłowa nazwa lub typ pliku", sizeof(uploadError)-1);
            return;
        }

        snprintf(uploadPath, sizeof(uploadPath), "/%s", fileName.c_str());

        // O_EXCL zabezpiecza przed nadpisaniem istniejącego pliku.
        if (!uploadFile.open(uploadPath, O_WRONLY | O_CREAT | O_EXCL)) {
            uploadFailed = true;
            strncpy(uploadError, "Nie można utworzyć pliku na karcie SD", sizeof(uploadError)-1);
            return;
        }
        uploadFileCreated = true;

    } else if (upload.status == UPLOAD_FILE_WRITE) {
        if (uploadFailed) return;

        if (upload.currentSize > 1024UL * 1024UL - uploadBytesWritten) {
            uploadFailed = true;
            strncpy(uploadError, "Przekroczono limit 1 MB", sizeof(uploadError)-1);
            if (uploadFile.isOpen()) uploadFile.close();
            if (uploadFileCreated && uploadPath[0] && rtcDisplay != nullptr) {
                rtcDisplay->getSdFat().remove(uploadPath);
                uploadFileCreated = false;
            }
            return;
        }

        size_t written = uploadFile.write(upload.buf, upload.currentSize);
        if (written != upload.currentSize) {
            uploadFailed = true;
            strncpy(uploadError, "Błąd zapisu na kartę SD", sizeof(uploadError)-1);
            uploadFile.close();
            if (uploadFileCreated && uploadPath[0] && rtcDisplay != nullptr) {
                rtcDisplay->getSdFat().remove(uploadPath);
                uploadFileCreated = false;
            }
            return;
        }
        uploadBytesWritten += written;

    } else if (upload.status == UPLOAD_FILE_END) {
        if (!uploadFailed && uploadFile.isOpen()) {
            if (!uploadFile.sync()) {
                uploadFailed = true;
                strncpy(uploadError, "Nie udało się zatwierdzić pliku", sizeof(uploadError)-1);
            }
            uploadFile.close();
        }
        if (uploadFailed && uploadFileCreated && uploadPath[0] && rtcDisplay != nullptr) {
            rtcDisplay->getSdFat().remove(uploadPath);
        }
        uploadFileCreated = false;
        uploadInProgress = false;

    } else if (upload.status == UPLOAD_FILE_ABORTED) {
        uploadFailed = true;
        strncpy(uploadError, "Przesyłanie zostało przerwane", sizeof(uploadError)-1);
        if (uploadFile.isOpen()) uploadFile.close();
        if (uploadFileCreated && uploadPath[0] && rtcDisplay != nullptr) {
            rtcDisplay->getSdFat().remove(uploadPath);
            uploadFileCreated = false;
        }
        uploadInProgress = false;
    }
}

static void handleUploadComplete() {
    bool success = !uploadFailed && !uploadInProgress && uploadBytesWritten > 0;
    String response;

    if (success) {
        response = "{\"success\":true,\"file\":\"";
        response += String(uploadPath).substring(1);
        response += "\",\"size\":";
        response += String((unsigned long)uploadBytesWritten);
        response += "}";
    } else {
        response = "{\"success\":false,\"message\":\"";
        response += uploadError[0] ? uploadError : "Nie udało się przesłać pliku";
        response += "\"}";
    }

    uploadBytesWritten = 0;
    uploadFailed = false;
    uploadInProgress = false;
    uploadFileCreated = false;
    uploadPath[0] = '\0';
    uploadError[0] = '\0';

    server.send(success ? 200 : 400, "application/json", response);
}

static String escapeJsonString(const String& input) {
    String output;
    output.reserve(input.length() + 8);
    for (size_t i = 0; i < input.length(); ++i) {
        char c = input[i];
        if (c == '"' || c == '\\') { output += '\\'; output += c; }
        else if (c == '\n') output += "\\n";
        else if (c == '\r') output += "\\r";
        else if (c == '\t') output += "\\t";
        else if ((uint8_t)c >= 0x20) output += c;
    }
    return output;
}

static const char* wifiSecurityName(int encryption) {
    switch (encryption) {
        case WIFI_AUTH_OPEN: return "otwarta";
        case WIFI_AUTH_WEP: return "WEP";
        case WIFI_AUTH_WPA_PSK: return "WPA";
        case WIFI_AUTH_WPA2_PSK: return "WPA2";
        case WIFI_AUTH_WPA_WPA2_PSK: return "WPA/WPA2";
        case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2-Enterprise";
#ifdef WIFI_AUTH_WPA3_PSK
        case WIFI_AUTH_WPA3_PSK: return "WPA3";
#endif
#ifdef WIFI_AUTH_WPA2_WPA3_PSK
        case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/WPA3";
#endif
        default: return "zabezpieczona";
    }
}

static void handleWiFiScanStart() {
    if (!startWiFiScan()) {
        server.send(500, "application/json", "{\"success\":false,\"message\":\"Nie udało się rozpocząć skanowania Wi-Fi.\"}");
        return;
    }
    server.send(200, "application/json", "{\"success\":true}");
}

static void handleWiFiScanResults() {
    int scanStatus = getWiFiScanStatus();
    if (scanStatus == WIFI_SCAN_RUNNING) {
        server.send(200, "application/json", "{\"status\":\"running\"}");
        return;
    }
    if (scanStatus == WIFI_SCAN_FAILED) {
        finishWiFiScan();
        server.send(200, "application/json", "{\"status\":\"failed\",\"message\":\"Skanowanie Wi-Fi nie powiodło się.\"}");
        return;
    }

    String json = "{\"status\":\"complete\",\"networks\":[";
    int count = getWiFiScanNetworkCount();
    for (int i = 0; i < count; ++i) {
        String ssid;
        int rssi = 0;
        int encryption = 0;
        if (!getWiFiScanNetwork(i, ssid, rssi, encryption) || ssid.length() == 0) continue;
        if (json[json.length() - 1] != '[') json += ',';
        json += "{\"ssid\":\"" + escapeJsonString(ssid) + "\",\"rssi\":" + String(rssi);
        json += ",\"security\":\"" + String(wifiSecurityName(encryption)) + "\"}";
    }
    json += "]}";
    finishWiFiScan();
    server.send(200, "application/json", json);
}

static void handleWiFiSTAConnect() {
    if (!startWiFiSTA()) {
        server.send(400, "application/json", "{\"success\":false,\"message\":\"Brak zapisanej sieci STA. Najpierw wybierz sieć i zapisz dane.\"}");
        return;
    }
    server.send(200, "application/json", "{\"success\":true,\"message\":\"Rozpoczęto łączenie z zapisaną siecią.\"}");
}

static void handleWiFiSTADisconnect() {
    stopWiFiSTA();
    server.send(200, "application/json", "{\"success\":true,\"message\":\"STA rozłączone. Sieć AP pozostaje aktywna.\"}");
}

static void handleWiFiAPConfig() {
    String ssid = server.arg("ssid");
    String password = server.arg("password");
    if (ssid.length() < 1 || ssid.length() > 32 ||
        (password.length() > 0 && (password.length() < 8 || password.length() > 63))) {
        server.send(400, "application/json", "{\"success\":false,\"message\":\"SSID musi mieć 1–32 znaki, a hasło 8–63 znaki.\"}");
        return;
    }
    if (!saveWiFiAPConfiguration(ssid, password)) {
        server.send(500, "application/json", "{\"success\":false,\"message\":\"Nie udało się zapisać konfiguracji AP.\"}");
        return;
    }
    server.send(200, "application/json", "{\"success\":true,\"message\":\"Zapisano. Nowa nazwa i hasło AP zaczną działać po ponownym uruchomieniu Inkplate.\"}");
}

static void handleWiFiSTAConfig() {
    String ssid = server.arg("ssid");
    String password = server.arg("password");
    bool dhcp = server.arg("dhcp") != "0";
    String ip = server.arg("ip"), mask = server.arg("mask"), gateway = server.arg("gateway"), dns1 = server.arg("dns1"), dns2 = server.arg("dns2");
    if (ssid.length() > 32 || password.length() > 63) {
        server.send(400, "application/json", "{\"success\":false,\"message\":\"SSID może mieć maksymalnie 32 znaki, a hasło 63 znaki.\"}");
        return;
    }
    if (!saveWiFiSTAConfiguration(ssid, password, dhcp, ip, mask, gateway, dns1, dns2)) {
        server.send(500, "application/json", "{\"success\":false,\"message\":\"Nie udało się zapisać konfiguracji STA.\"}");
        return;
    }
    if (ssid.length() == 0) {
        server.send(200, "application/json", "{\"success\":true,\"message\":\"Usunięto zapisane dane STA. Połączenie jest wyłączone.\"}");
    } else {
        server.send(200, "application/json", "{\"success\":true,\"message\":\"Dane zapisane. Rozpoczęto łączenie z wybraną siecią.\"}");
    }
}

static void handleNotFound() {

    server.send(
        404,
        "text/plain; charset=utf-8",
        "InkplateClock: strona nie istnieje"
    );
}

// ==========================================
// INICJALIZACJA SERWERA
// ==========================================

void initWebServer(Inkplate &display, WeatherData &data) {

    Serial.println();
    Serial.println("===== WEB SERVER =====");

    rtcDisplay = &display;
    weatherData = &data;

    server.on("/", HTTP_GET, handleRoot);

    server.on("/wifi-ap-config", HTTP_POST, handleWiFiAPConfig);
    server.on("/wifi-sta-config", HTTP_POST, handleWiFiSTAConfig);
    server.on("/wifi-scan-start", HTTP_GET, handleWiFiScanStart);
    server.on("/wifi-scan-results", HTTP_GET, handleWiFiScanResults);
    server.on("/wifi-sta-connect", HTTP_POST, handleWiFiSTAConnect);
    server.on("/wifi-sta-disconnect", HTTP_POST, handleWiFiSTADisconnect);

    server.on("/weather-data", HTTP_GET, handleWeatherData);

    server.on("/weather-chart-data", HTTP_GET, handleWeatherChartData);

    server.on("/battery-history-data", HTTP_GET, handleBatteryHistoryData);

    server.on("/time", HTTP_GET, handleRtcTime);

    server.on("/battery", HTTP_GET, handleBatteryVoltage);

    server.on("/battery-history-files", HTTP_GET, handleBatteryHistoryFiles);

    server.on("/download-battery-history", HTTP_GET, handleBatteryHistoryDownload);

    server.on("/clear-battery-history", HTTP_POST, handleClearBatteryHistory);

    server.on("/upload", HTTP_POST, handleUploadComplete, handleFileUpload);

    server.on("/last-update", HTTP_GET, handleLastUpdate);

    server.on("/sync-history", HTTP_GET, handleSyncHistory);

    server.on("/sync", HTTP_POST, handleSyncTime);

    server.on("/storage", HTTP_GET, handleStorageDiagnostics);

    server.on("/history-files", HTTP_GET, handleHistoryFiles);

    server.on("/download-history", HTTP_GET, handleHistoryDownload);

    server.on("/clear-history", HTTP_POST, handleClearHistory);

    server.onNotFound(handleNotFound);

    server.begin();

    Serial.println("WebServer uruchomiony");

    Serial.print("Adres: http://");
    Serial.println(WiFi.softAPIP());
}

// ==========================================
// OBSLUGA SERWERA
// ==========================================

void handleWebServer() {

    server.handleClient();
}