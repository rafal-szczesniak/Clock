#include "NtpManager.h"
#include "TimeManager.h"
#include "SyncHistoryManager.h"
#include "../Network/WiFiManager.h"
#include "../Display/DisplayManager.h"
#include "../Config/config.h"
#include <Arduino.h>
#include <WiFi.h>
#include <time.h>
#include <stdlib.h>
#include <sys/time.h>
#include <esp_sntp.h>

static Inkplate* ntpDisplay = nullptr;
static bool previousStaConnected = false;
static bool ntpRequestActive = false;
static unsigned long ntpRequestStarted = 0;
static unsigned long nextNtpAttempt = 0;
static unsigned long lastSuccessfulNtpMillis = 0;
static const unsigned long NTP_TIMEOUT_MS = 30000UL;
static const unsigned long NTP_RETRY_MS = 300000UL;
static const unsigned long NTP_INTERVAL_MS = 86400000UL;
static const int32_t NTP_ADJUST_THRESHOLD_SECONDS = 5;

static uint32_t rtcTimestamp() {
    if (!ntpDisplay) return 0;
    uint32_t value = 0;
    return getUtcTimestamp(*ntpDisplay, value) ? value : 0;
}

static void startNtpRequest() {
    if (!isWiFiSTAConnected()) return;
    sntp_set_sync_status(SNTP_SYNC_STATUS_RESET);
    configTzTime(TIME_ZONE, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
    ntpRequestActive = true;
    ntpRequestStarted = millis();
    Serial.println("NTP: rozpoczęto synchronizację");
}

void initNtpManager(Inkplate& display) {
    ntpDisplay = &display;
    initSyncHistoryManager();
    previousStaConnected = isWiFiSTAConnected();
    nextNtpAttempt = 0;
    Serial.println("NTP Manager: gotowy");
}

void handleNtpManager() {
    if (!ntpDisplay) return;
    bool connected = isWiFiSTAConnected();
    unsigned long nowMs = millis();

    if (!connected) {
        previousStaConnected = false;
        ntpRequestActive = false;
        return;
    }

    if (!previousStaConnected) {
        previousStaConnected = true;
        nextNtpAttempt = 0;
        ntpRequestActive = false;
        Serial.println("NTP: wykryto połączenie STA");
    }

    if (!ntpRequestActive) {
        bool due = (lastSuccessfulNtpMillis == 0) ||
                   (nowMs - lastSuccessfulNtpMillis >= NTP_INTERVAL_MS);
        if (due && (nextNtpAttempt == 0 || (long)(nowMs - nextNtpAttempt) >= 0)) {
            startNtpRequest();
        }
        return;
    }

    if (sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED) {
        struct timeval tv;
        gettimeofday(&tv, nullptr);
        time_t ntpTime = tv.tv_sec;
        if (ntpTime < 1700000000) return;

        RtcDateTime ntpDate;
        struct tm utc;
        if (gmtime_r(&ntpTime, &utc) == nullptr) return;
        ntpDate.year = utc.tm_year + 1900;
        ntpDate.month = utc.tm_mon + 1;
        ntpDate.day = utc.tm_mday;
        ntpDate.hour = utc.tm_hour;
        ntpDate.minute = utc.tm_min;
        ntpDate.second = utc.tm_sec;
        ntpDate.weekday = utc.tm_wday;

        uint32_t before = rtcTimestamp();
        int32_t difference = before ? static_cast<int32_t>(static_cast<int64_t>(ntpTime) - before) : 0;
        bool adjusted = false;
        if (!before || llabs(static_cast<long long>(difference)) > NTP_ADJUST_THRESHOLD_SECONDS) {
            adjusted = setRtcDateTime(*ntpDisplay, ntpDate);
        } else {
            adjusted = true;
        }

        if (adjusted) {
            lastSuccessfulNtpMillis = nowMs;
            nextNtpAttempt = 0;
            addSyncHistoryEntry(static_cast<uint32_t>(ntpTime), SYNC_SOURCE_NTP, difference,
                (before && llabs(static_cast<long long>(difference)) <= NTP_ADJUST_THRESHOLD_SECONDS) ? SYNC_RESULT_NO_ADJUSTMENT : SYNC_RESULT_SUCCESS,
                (before && llabs(static_cast<long long>(difference)) <= NTP_ADJUST_THRESHOLD_SECONDS) ? "Różnica do 5 s; bez korekty" : "Czas RTC skorygowany");
            if (!before || llabs(static_cast<long long>(difference)) > NTP_ADJUST_THRESHOLD_SECONDS) {
                drawClockScreen(*ntpDisplay, ntpDate);
            }
            Serial.printf("NTP: sukces, różnica %ld s\n", (long)difference);
        } else {
            addSyncHistoryEntry(static_cast<uint32_t>(ntpTime), SYNC_SOURCE_NTP, difference, SYNC_RESULT_FAILED, "Nie udało się ustawić RTC");
            nextNtpAttempt = nowMs + NTP_RETRY_MS;
        }
        ntpRequestActive = false;
        return;
    }

    if (nowMs - ntpRequestStarted >= NTP_TIMEOUT_MS) {
        addSyncHistoryEntry(rtcTimestamp(), SYNC_SOURCE_NTP, 0, SYNC_RESULT_FAILED, "Brak odpowiedzi serwera NTP");
        ntpRequestActive = false;
        nextNtpAttempt = nowMs + NTP_RETRY_MS;
        Serial.println("NTP: timeout; kolejna próba za 5 minut");
    }
}
