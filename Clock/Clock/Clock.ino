#include "Inkplate.h"

#include "src/Config/config.h"
#include "src/Time/TimeManager.h"
#include "src/Time/NtpManager.h"
#include "src/Time/SyncHistoryManager.h"
#include "src/Display/DisplayManager.h"
#include "src/Network/WiFiManager.h"
#include "src/Network/WebServerManager.h"
#include "src/Storage/StorageManager.h"
#include "src/Statistics/StatisticsManager.h"
#include "src/Sensor/SensorManager.h"
#include "src/System/ScheduleManager.h"
#include "src/Config/WeatherData.h"

#include <time.h>
#include <math.h>
#include <Preferences.h>

Inkplate display(INKPLATE_1BIT);

// Aktualizacja zegara
unsigned long lastClockUpdate = 0;
uint8_t lastDisplayedSecond = 255;

static WeatherData clockWeatherData;

static const unsigned long BATTERY_LOG_INTERVAL_MS = 300000UL;
static unsigned long lastBatteryLogTime = 0;

// Przycisk WAKE na Inkplate 5 V2 (GPIO36, aktywny stan niski).
static const int WAKE_BUTTON_PIN = 36;
static const unsigned long WAKE_LONG_PRESS_MS = 1200UL;
static bool analogViewActive = false;
static Preferences displayPreferences;
static bool wakeWasPressed = false;
static bool wakeLongPressHandled = false;
static unsigned long wakePressStarted = 0;

static double readBatteryTrimmedMean(Inkplate& inkplate) {
    double samples[10];
    for (int i = 0; i < 10; ++i) {
        samples[i] = inkplate.readBattery();
        if (i < 9) delay(100);
    }
    double minimum = samples[0], maximum = samples[0], sum = 0.0;
    for (int i = 0; i < 10; ++i) {
        if (!isfinite(samples[i]) || samples[i] <= 0.0 || samples[i] > 6.0) return NAN;
        if (samples[i] < minimum) minimum = samples[i];
        if (samples[i] > maximum) maximum = samples[i];
        sum += samples[i];
    }
    return (sum - minimum - maximum) / 8.0;
}


void setup() {

    Serial.begin(115200);
    delay(2000);

    Serial.println();
    Serial.println("================================");
    Serial.println("INKPLATE CLOCK START");
    Serial.println("================================");

    // ======================================
    // STREFA CZASOWA
    // ======================================

    setenv("TZ", TIME_ZONE, 1);
    tzset();

    Serial.print("Strefa czasowa: ");
    Serial.println(TIME_ZONE);

    // ======================================
    // WYSWIETLACZ
    // ======================================

    display.begin();
    pinMode(WAKE_BUTTON_PIN, INPUT);

    display.setRotation(0);

    Serial.printf(
        "Szerokosc: %d, wysokosc: %d\n",
        display.width(),
        display.height()
    );

    Serial.println("Display initialized");

    initDisplayManager();

    // Przywrócenie ostatnio używanego widoku z pamięci NVS.
    displayPreferences.begin("clockview", false);
    analogViewActive = displayPreferences.getBool("analog", false);
    setAnalogDisplayMode(analogViewActive);
    Serial.println(analogViewActive
        ? "Przywrocono widok analogowy"
        : "Przywrocono widok cyfrowy");

    initStatisticsManager();

    // ======================================
    // RTC
    // ======================================

    initTimeManager(display);
    initSyncHistoryManager();

    RtcDateTime now;

    if (readRtcDateTime(display, now)) {

        Serial.println("RTC OK");

        drawClockScreen(display, now);

        // Zapamietujemy sekunde wyswietlona przy starcie.
        lastDisplayedSecond = now.second;
        lastClockUpdate = millis();

        Serial.println("Screen drawn");

    } else {

        Serial.println("RTC ERROR");

        display.clearDisplay();
        display.setTextColor(BLACK);
        display.setTextSize(3);
        display.setCursor(50, 100);
        display.print("USTAW CZAS RTC");
        display.display();
    }

    // ======================================
    // KARTA SD
    // ======================================

    if (initStorageManager(display)) {
        Serial.println("SD READY");

        // Wczytanie historii 24 godzin dla wykresow.
        bool historyLoaded = loadWeatherHistory(clockWeatherData);

        if (historyLoaded) {
            Serial.printf(
                "Historia wykresow: %d rekordow\n",
                clockWeatherData.historyCount
            );
        } else {
            Serial.println("Brak historii wykresow z ostatnich 24 godzin");
        }

        // Statystyki liczymy niezaleznie z pelnych 7 dni.
        calculateWeatherStatistics(clockWeatherData);

        // Przekazujemy dane ekranu nawet wtedy, gdy brakuje
        // historii 24h, aby pola bez danych pozostaly jako --.-.
        setDisplayWeatherData(clockWeatherData);

        if (readRtcDateTime(display, now)) {
            drawClockScreen(display, now);
        }
    }
    else {
        Serial.println("SD NOT READY");
    }

    // ======================================
    // CZUJNIK SHT40
    // ======================================

    if (initSensorManager()) {
        Serial.println("SHT40 READY");
    } else {
        Serial.println("SHT40 NOT READY");
    }

    // ======================================
    // WIFI
    // ======================================

    initWiFiManager();

    if (startWiFiAP()) {

        Serial.println("WIFI AP READY");

        Serial.print("SSID: ");
        Serial.println(getWiFiAPSSID());

        Serial.print("Adres: http://");
        Serial.println(WiFi.softAPIP());

    }
    else {

        Serial.println("WIFI AP ERROR");

    }

    // ======================================
    // HISTORIA NAPIĘCIA AKUMULATORA
    // Pierwszy zapis po uruchomieniu, kolejne co 5 minut.
    // ======================================

    lastBatteryLogTime = millis() - BATTERY_LOG_INTERVAL_MS;

    // ======================================
    // SERWER WWW
    // ======================================

    initWebServer(display, clockWeatherData);

    // ======================================
    // SYNCHRONIZACJA NTP
    // ======================================

    initNtpManager(display);

    // ======================================
    // HARMONOGRAM POMIAROW
    // ======================================

    initScheduleManager();

    Serial.println();
    Serial.println("INKPLATE CLOCK READY");
}

void loop() {

    // Długie przytrzymanie WAKE przełącza standardowy/analogowy widok.
    const bool wakePressed = (digitalRead(WAKE_BUTTON_PIN) == LOW);
    if (wakePressed && !wakeWasPressed) {
        wakePressStarted = millis();
        wakeLongPressHandled = false;
    }
    if (wakePressed && !wakeLongPressHandled &&
        millis() - wakePressStarted >= WAKE_LONG_PRESS_MS) {
        wakeLongPressHandled = true;
        analogViewActive = !analogViewActive;
        setAnalogDisplayMode(analogViewActive);
        // Zapis od razu po przełączeniu, aby wybór przetrwał restart.
        displayPreferences.putBool("analog", analogViewActive);
        RtcDateTime viewTime;
        if (readRtcDateTime(display, viewTime)) {
            if (analogViewActive) drawAnalogClockScreen(display, viewTime, clockWeatherData);
            else drawClockScreen(display, viewTime);
            lastDisplayedSecond = viewTime.second;
            lastClockUpdate = millis();
        }
        Serial.println(analogViewActive ? "Widok analogowy: wlaczony" : "Widok standardowy: wlaczony");
    }
    wakeWasPressed = wakePressed;

    // Obsluga Wi-Fi
    handleWiFiManager();

    // Ikony odzwierciedlaja rzeczywisty stan polaczen.
    // Zmiana któregokolwiek stanu powoduje pelne odswiezenie ekranu.
    static bool lastApIconState = false;
    static bool lastStaIconState = false;
    const bool apIconState = isWiFiAPClientConnected();
    const bool staIconState = isWiFiSTAConnected();

    if (apIconState != lastApIconState || staIconState != lastStaIconState) {
        lastApIconState = apIconState;
        lastStaIconState = staIconState;
        setNetworkIconStates(apIconState, staIconState);

        RtcDateTime networkViewTime;
        if (readRtcDateTime(display, networkViewTime)) {
            // drawClockScreen respektuje aktywny tryb cyfrowy/analogowy.
            drawClockScreen(display, networkViewTime);
            lastDisplayedSecond = networkViewTime.second;
            lastClockUpdate = millis();
        }
    }

    // Obsluga serwera WWW
    handleWebServer();

    // Nieblokująca synchronizacja czasu przez NTP (wyłącznie przez STA).
    handleNtpManager();

    // Harmonogram SHT40, zapis CSV, statystyki i ekran.
    handleScheduleManager(display, clockWeatherData);

    // Historia napięcia akumulatora — zapis co 5 minut.
    if (millis() - lastBatteryLogTime >= BATTERY_LOG_INTERVAL_MS) {
        lastBatteryLogTime = millis();

        RtcDateTime batteryDateTime;
        double batteryVoltage = readBatteryTrimmedMean(display);

        if (readRtcDateTime(display, batteryDateTime) &&
            isfinite(batteryVoltage) &&
            batteryVoltage > 0.0 &&
            batteryVoltage <= 6.0) {
            if (appendBatteryVoltageRecord(
                batteryDateTime,
                static_cast<float>(batteryVoltage)
            )) {
                Serial.printf("Battery history: %.3f V zapisano\n", batteryVoltage);
            } else {
                Serial.println("Battery history: blad zapisu");
            }
        } else {
            Serial.println("Battery history: niepoprawny odczyt napiecia lub RTC");
        }
    }

    // ======================================
    // AKTUALIZACJA ZEGARA CO SEKUNDE
    // ======================================

    if (millis() - lastClockUpdate >= CLOCK_UPDATE_INTERVAL) {

        lastClockUpdate = millis();

        RtcDateTime now;

        if (readRtcDateTime(display, now)) {

            // Aktualizujemy ekran tylko po zmianie sekundy.
            if (now.second != lastDisplayedSecond) {

                if (analogViewActive) updateAnalogClockScreen(display, now, clockWeatherData);
                else updateClockDisplay(display, now);

                lastDisplayedSecond = now.second;
            }
        }
    }
}
