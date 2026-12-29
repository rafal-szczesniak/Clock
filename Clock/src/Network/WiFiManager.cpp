#include "WiFiManager.h"
#include "../Config/config.h"

#include <Arduino.h>
#include <WiFi.h>
#include <Preferences.h>
#include <string.h>

// ==========================================
// ZMIENNE WEWNETRZNE
// ==========================================

static bool apActive = false;
static bool staConfigured = false;
static bool staEnabled = false;

static Preferences wifiPreferences;
static String apSsid;
static String apPassword;
static String staSsid;
static String staPassword;
static bool staUseDhcp = true;
static String staIp, staMask, staGateway, staDns1, staDns2;

static unsigned long lastStaAttempt = 0;
static bool wifiScanInProgress = false;
static bool resumeStaAfterScan = false;

static const unsigned long STA_RETRY_INTERVAL = 15000UL;

static bool applySTAAddressConfig() {
    if (staUseDhcp) {
        IPAddress zero(0, 0, 0, 0);
        return WiFi.config(zero, zero, zero);
    }
    IPAddress ip, gateway, mask, dns1, dns2;
    if (!ip.fromString(staIp) || !gateway.fromString(staGateway) ||
        !mask.fromString(staMask)) return false;
    bool hasDns1 = staDns1.length() == 0 || dns1.fromString(staDns1);
    bool hasDns2 = staDns2.length() == 0 || dns2.fromString(staDns2);
    if (!hasDns1 || !hasDns2) return false;
    if (staDns1.length() == 0) dns1 = IPAddress(0,0,0,0);
    if (staDns2.length() == 0) dns2 = IPAddress(0,0,0,0);
    return WiFi.config(ip, gateway, mask, dns1, dns2);
}

// ==========================================
// INICJALIZACJA WIFI
// ==========================================

void initWiFiManager() {

    Serial.println();
    Serial.println("===== WIFI MANAGER =====");

    wifiPreferences.begin("clockwifi", false);

    apSsid = wifiPreferences.getString("ap_ssid", WIFI_AP_SSID);
    apPassword = wifiPreferences.getString("ap_pass", WIFI_AP_PASSWORD);
    staSsid = wifiPreferences.getString("sta_ssid", WIFI_STA_SSID);
    staPassword = wifiPreferences.getString("sta_pass", WIFI_STA_PASSWORD);
    staUseDhcp = wifiPreferences.getBool("sta_dhcp", true);
    staIp = wifiPreferences.getString("sta_ip", "");
    staMask = wifiPreferences.getString("sta_mask", "");
    staGateway = wifiPreferences.getString("sta_gw", "");
    staDns1 = wifiPreferences.getString("sta_dns1", "");
    staDns2 = wifiPreferences.getString("sta_dns2", "");

    staConfigured = (staSsid.length() > 0);
    staEnabled = staConfigured;

    // AP jest uruchamiany zaraz po tej funkcji przez startWiFiAP().
    // Jeżeli zapisano dane routera, przygotowujemy tryb AP+STA i
    // rozpoczynamy łączenie bez blokowania uruchomienia własnego AP.
    if (staConfigured) {
        WiFi.mode(WIFI_AP_STA);
        WiFi.setAutoReconnect(true);
        applySTAAddressConfig();
        WiFi.begin(staSsid.c_str(), staPassword.c_str());
        lastStaAttempt = millis();
        Serial.print("STA: automatyczna proba polaczenia z siecia ");
        Serial.println(staSsid);
    } else {
        WiFi.mode(WIFI_AP);
        Serial.println("STA: brak zapisanych danych routera");
    }

    Serial.println("AP: uruchamiany niezaleznie od wyniku polaczenia STA");
}

// ==========================================
// URUCHOMIENIE ACCESS POINT
// ==========================================

bool startWiFiAP() {

    if (apActive) {
        return true;
    }

    Serial.println();
    Serial.println("Uruchamianie AP...");

    WiFi.mode(staEnabled ? WIFI_AP_STA : WIFI_AP);

    bool result = WiFi.softAP(
        apSsid.c_str(),
        apPassword.c_str()
    );

    if (result) {

        apActive = true;

        Serial.println("AP uruchomiony");

        Serial.print("SSID: ");
        Serial.println(apSsid);

        Serial.print("IP: ");
        Serial.println(WiFi.softAPIP());

        return true;
    }

    Serial.println("BLAD: nie uruchomiono AP");

    return false;
}

// ==========================================
// WYLACZENIE ACCESS POINT
// ==========================================

void stopWiFiAP() {

    if (!apActive) {
        return;
    }

    WiFi.softAPdisconnect(true);

    apActive = false;

    if (staEnabled) {
        WiFi.mode(WIFI_STA);
    } else {
        WiFi.mode(WIFI_OFF);
    }

    Serial.println("AP wylaczony");
}

// ==========================================
// OBSLUGA WIFI
// ==========================================

void handleWiFiManager() {

    static int lastClients = -1;
    static bool previousStaConnected = false;

    const bool staConnected =
        staEnabled && staConfigured && WiFi.status() == WL_CONNECTED;

    // Informacje o routerze wypisujemy tylko przy nawiazaniu polaczenia,
    // aby nie zasmiecac Monitora portu szeregowego.
    if (staConnected && !previousStaConnected) {
        Serial.println();
        Serial.println("===== WIFI STA: POLACZONO Z ROUTEREM =====");
        Serial.print("SSID routera: ");
        Serial.println(WiFi.SSID());
        Serial.print("Adres IP Inkplate: ");
        Serial.println(WiFi.localIP());
        Serial.print("Brama: ");
        Serial.println(WiFi.gatewayIP());
        Serial.print("Maska podsieci: ");
        Serial.println(WiFi.subnetMask());
        Serial.print("DNS 1: ");
        Serial.println(WiFi.dnsIP(0));
        Serial.print("DNS 2: ");
        Serial.println(WiFi.dnsIP(1));
        Serial.print("Sila sygnalu: ");
        Serial.print(WiFi.RSSI());
        Serial.println(" dBm");
        Serial.println("==========================================");
    } else if (!staConnected && previousStaConnected) {
        Serial.println("WiFi STA: utracono polaczenie z routerem");
    }

    previousStaConnected = staConnected;

    int clients = WiFi.softAPgetStationNum();

    if (clients != lastClients) {

        lastClients = clients;

        Serial.print("AP - liczba podlaczonych urzadzen: ");
        Serial.println(clients);
    }

    if (!staEnabled || !staConfigured) {
        return;
    }

    // Nie rozpoczynaj ponownego laczenia STA w trakcie skanowania.
    // ESP32 nie powinien jednoczesnie inicjowac polaczenia i skanowania.
    if (wifiScanInProgress) {
        return;
    }

    if (WiFi.status() != WL_CONNECTED) {

        if (millis() - lastStaAttempt >= STA_RETRY_INTERVAL) {

            lastStaAttempt = millis();

            Serial.println("WiFi STA: ponawianie polaczenia");

            applySTAAddressConfig();
            WiFi.begin(
                staSsid.c_str(),
                staPassword.c_str()
            );
        }
    }
}

// ==========================================
// ODCZYT STATUSU WIFI
// ==========================================

WiFiStatus getWiFiStatus() {

    bool staConnected =
        staEnabled && staConfigured &&
        (WiFi.status() == WL_CONNECTED);

    if (apActive && staConnected) {
        return WIFI_STATUS_AP_STA;
    }

    if (apActive) {
        return WIFI_STATUS_AP;
    }

    if (staConnected) {
        return WIFI_STATUS_STA;
    }

    return WIFI_STATUS_OFF;
}

// ==========================================
// STATUS TEKSTOWY
// ==========================================

const char* getWiFiStatusText() {

    switch (getWiFiStatus()) {

        case WIFI_STATUS_AP:
            return "AP";

        case WIFI_STATUS_STA:
            return "STA";

        case WIFI_STATUS_AP_STA:
            return "AP+STA";

        default:
            return "OFF";
    }
}

// ==========================================
// KONTROLA STANU
// ==========================================

bool isWiFiAPActive() {
    return apActive;
}

bool isWiFiSTAConnected() {

    return staEnabled && staConfigured &&
           WiFi.status() == WL_CONNECTED;
}

bool isWiFiAPClientConnected() {
    return apActive && WiFi.softAPgetStationNum() > 0;
}


// ==========================================
// ODCZYT I ZAPIS KONFIGURACJI
// ==========================================

String getWiFiAPSSID() { return apSsid; }
String getWiFiSTA_SSID() { return staSsid; }

bool saveWiFiAPConfiguration(const String& ssid, const String& password) {
    if (ssid.length() < 1 || ssid.length() > 32) return false;
    if (password.length() != 0 && (password.length() < 8 || password.length() > 63)) return false;

    if (password.length() > 0) apPassword = password;
    apSsid = ssid;

    if (wifiPreferences.putString("ap_ssid", apSsid) == 0) return false;
    if (wifiPreferences.putString("ap_pass", apPassword) == 0) return false;

    // Zmiana parametrów AP jest aktywowana po restarcie,
    // aby nie zerwać połączenia telefonu przed odpowiedzią HTTP.
    return true;
}

bool saveWiFiSTAConfiguration(const String& ssid, const String& password, bool useDhcp, const String& ip, const String& mask, const String& gateway, const String& dns1, const String& dns2) {
    if (ssid.length() > 32 || password.length() > 63) return false;
    if (ssid.length() > 0 && password.length() > 0 && password.length() < 8) return false;

    String newPassword = password;
    if (ssid.length() > 0 && password.length() == 0 && ssid == staSsid) {
        newPassword = staPassword;
    }

    if (!useDhcp) {
        IPAddress parsed;
        if (!parsed.fromString(ip) || !parsed.fromString(mask) || !parsed.fromString(gateway) ||
            (dns1.length() && !parsed.fromString(dns1)) ||
            (dns2.length() && !parsed.fromString(dns2))) return false;
    }
    // Najpierw zapisujemy konfigurację. Hasło nigdy nie jest udostępniane
    // przez funkcje odczytu ani interfejs WWW.
    if (wifiPreferences.putString("sta_ssid", ssid) == 0) return false;
    if (wifiPreferences.putString("sta_pass", newPassword) == 0) return false;
    wifiPreferences.putBool("sta_dhcp", useDhcp);
    wifiPreferences.putString("sta_ip", ip);
    wifiPreferences.putString("sta_mask", mask);
    wifiPreferences.putString("sta_gw", gateway);
    wifiPreferences.putString("sta_dns1", dns1);
    wifiPreferences.putString("sta_dns2", dns2);
    staUseDhcp = useDhcp; staIp = ip; staMask = mask; staGateway = gateway; staDns1 = dns1; staDns2 = dns2;

    staSsid = ssid;
    staPassword = newPassword;
    staConfigured = (staSsid.length() > 0);

    if (!staConfigured) {
        staEnabled = false;
        WiFi.setAutoReconnect(false);
        WiFi.disconnect(false, false);
        if (apActive) WiFi.mode(WIFI_AP);
        else WiFi.mode(WIFI_OFF);
        Serial.println("WiFi STA: konfiguracja wyczyszczona");
        return true;
    }

    // Po zapisaniu nowej sieci od razu rozpoczynamy łączenie.
    staEnabled = true;
    WiFi.setAutoReconnect(true);
    if (apActive) WiFi.mode(WIFI_AP_STA);
    else WiFi.mode(WIFI_STA);
    WiFi.disconnect(false, false);
    applySTAAddressConfig();
    WiFi.begin(staSsid.c_str(), staPassword.c_str());
    lastStaAttempt = millis();

    Serial.print("WiFi STA: zapisano i rozpoczęto łączenie z siecią ");
    Serial.println(staSsid);
    return true;
}

bool startWiFiSTA() {
    if (!staConfigured || staSsid.length() == 0) return false;

    if (apActive) WiFi.mode(WIFI_AP_STA);
    else WiFi.mode(WIFI_STA);

    WiFi.setAutoReconnect(true);
    WiFi.disconnect(false, false);

    staEnabled = true;
    if (apActive) WiFi.mode(WIFI_AP_STA);
    else WiFi.mode(WIFI_STA);
    applySTAAddressConfig();
    WiFi.begin(staSsid.c_str(), staPassword.c_str());
    lastStaAttempt = millis();

    Serial.print("WiFi STA: laczenie z siecia ");
    Serial.println(staSsid);
    return true;
}

void stopWiFiSTA() {
    staEnabled = false;
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false, false);
    if (apActive) WiFi.mode(WIFI_AP);
    else WiFi.mode(WIFI_OFF);
    Serial.println("WiFi STA: wylaczone przez uzytkownika");
}

bool isWiFiSTAEnabled() {
    return staEnabled;
}

bool startWiFiScan() {
    int currentScan = WiFi.scanComplete();
    if (currentScan == WIFI_SCAN_RUNNING) {
        wifiScanInProgress = true;
        return true;
    }

    WiFi.scanDelete();
    wifiScanInProgress = false;
    resumeStaAfterScan = false;

    // Skanowanie wymaga interfejsu STA. Tryb AP+STA pozwala utrzymac
    // polaczenie telefonu z wlasnym punktem dostepowym Inkplate.
    if (apActive) WiFi.mode(WIFI_AP_STA);
    else WiFi.mode(WIFI_STA);
    delay(150);

    // Gdy STA wlasnie probuje laczyc sie z routerem, ESP32 moze odrzucic
    // start skanowania (ESP_ERR_WIFI_STATE). Wstrzymujemy tylko probe STA;
    // AP pozostaje aktywny, a polaczenie STA wznowimy po skanowaniu.
    if (staEnabled && staConfigured && WiFi.status() != WL_CONNECTED) {
        WiFi.disconnect(false, false);
        resumeStaAfterScan = true;
        delay(150);
    }

    // Krotkie ponowienia pomagaja po zmianie trybu Wi-Fi lub zakonczeniu
    // poprzedniej operacji radiowej.
    for (int attempt = 0; attempt < 3; ++attempt) {
        int result = WiFi.scanNetworks(true, true);
        if (result != WIFI_SCAN_FAILED) {
            wifiScanInProgress = true;
            Serial.println("WiFi scan: rozpoczęto skanowanie asynchroniczne");
            return true;
        }
        Serial.print("WiFi scan: nie udalo sie uruchomic (proba ");
        Serial.print(attempt + 1);
        Serial.println("/3)");
        delay(300);
        WiFi.scanDelete();
    }

    // Przywracamy STA rowniez wtedy, gdy skanowania nie udalo sie uruchomic.
    if (resumeStaAfterScan) {
        applySTAAddressConfig();
        WiFi.begin(staSsid.c_str(), staPassword.c_str());
        lastStaAttempt = millis();
        resumeStaAfterScan = false;
    }
    if (!staEnabled) {
        if (apActive) WiFi.mode(WIFI_AP);
        else WiFi.mode(WIFI_OFF);
    }
    return false;
}

void finishWiFiScan() {
    WiFi.scanDelete();
    wifiScanInProgress = false;

    if (resumeStaAfterScan && staEnabled && staConfigured) {
        applySTAAddressConfig();
        WiFi.begin(staSsid.c_str(), staPassword.c_str());
        lastStaAttempt = millis();
        resumeStaAfterScan = false;
        Serial.println("WiFi STA: wznowiono laczenie po skanowaniu");
    }

    if (!staEnabled) {
        if (apActive) WiFi.mode(WIFI_AP);
        else WiFi.mode(WIFI_OFF);
    }
}

int getWiFiScanStatus() {
    return WiFi.scanComplete();
}

int getWiFiScanNetworkCount() {
    int result = WiFi.scanComplete();
    return result >= 0 ? result : 0;
}

bool getWiFiScanNetwork(int index, String& ssid, int& rssi, int& encryption) {
    int count = WiFi.scanComplete();
    if (count < 0 || index < 0 || index >= count) return false;

    ssid = WiFi.SSID(index);
    rssi = WiFi.RSSI(index);
    encryption = static_cast<int>(WiFi.encryptionType(index));
    return true;
}

bool getWiFiSTAStaticConfig(bool& useDhcp, String& ip, String& mask, String& gateway, String& dns1, String& dns2) {
    useDhcp = staUseDhcp; ip = staIp; mask = staMask; gateway = staGateway; dns1 = staDns1; dns2 = staDns2;
    return true;
}
