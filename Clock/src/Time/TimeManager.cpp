#include "TimeManager.h"
#include <Arduino.h>

// ==========================================
// ROK PRZESTĘPNY
// ==========================================

static bool isLeapYear(uint16_t year) {
    return (year % 4 == 0 &&
           (year % 100 != 0 || year % 400 == 0));
}

// ==========================================
// LICZBA DNI W MIESIĄCU
// ==========================================

static uint8_t daysInMonth(uint16_t year, uint8_t month) {

    static const uint8_t days[] = {
        31, 28, 31, 30, 31, 30,
        31, 31, 30, 31, 30, 31
    };

    if (month < 1 || month > 12) {
        return 0;
    }

    if (month == 2 && isLeapYear(year)) {
        return 29;
    }

    return days[month - 1];
}

// ==========================================
// WALIDACJA DATY I CZASU
// ==========================================

static bool validateDate(const RtcDateTime &dt) {

    if (dt.year < 1970 || dt.year > 2099)
        return false;

    if (dt.month < 1 || dt.month > 12)
        return false;

    if (dt.day < 1 ||
        dt.day > daysInMonth(dt.year, dt.month))
        return false;

    if (dt.hour > 23)
        return false;

    if (dt.minute > 59)
        return false;

    if (dt.second > 59)
        return false;

    if (dt.weekday > 6)
        return false;

    return true;
}

// ==========================================
// ODCZYT DATY I GODZINY RTC
// Wszystkie wartości UTC
// ==========================================

bool readRtcDateTime(
    Inkplate &display,
    RtcDateTime &dateTime
) {

    display.rtc.getRtcData();

    dateTime.year = display.rtc.getYear();

    dateTime.month = display.rtc.getMonth();
    dateTime.day = display.rtc.getDay();

    dateTime.weekday = display.rtc.getWeekday();

    dateTime.hour = display.rtc.getHour();
    dateTime.minute = display.rtc.getMinute();
    dateTime.second = display.rtc.getSecond();

    return validateDate(dateTime);
}

// ==========================================
// USTAWIANIE RTC
// Podawana data i godzina UTC
// ==========================================

bool setRtcDateTime(
    Inkplate &display,
    const RtcDateTime &dateTime
) {

    if (!validateDate(dateTime)) {
        return false;
    }

    display.rtc.setTime(
        dateTime.hour,
        dateTime.minute,
        dateTime.second
    );

    display.rtc.setDate(
        dateTime.weekday,
        dateTime.day,
        dateTime.month,
        dateTime.year
    );

    // Kontrola zapisu
    RtcDateTime verify;

    if (!readRtcDateTime(display, verify)) {
        return false;
    }

    return (
        verify.year == dateTime.year &&
        verify.month == dateTime.month &&
        verify.day == dateTime.day &&
        verify.hour == dateTime.hour &&
        verify.minute == dateTime.minute
    );
}

// ==========================================
// KONWERSJA DATY NA UNIX UTC
// ==========================================

static uint32_t dateToUnixUtc(const RtcDateTime &dt) {

    static const uint16_t daysBeforeMonth[] = {
        0, 0, 31, 59, 90, 120, 151,
        181, 212, 243, 273, 304, 334
    };

    uint32_t days = 0;

    // Pełne lata od 1970
    for (uint16_t year = 1970; year < dt.year; year++) {
        days += isLeapYear(year) ? 366UL : 365UL;
    }

    // Pełne miesiące bieżącego roku
    days += daysBeforeMonth[dt.month];

    if (dt.month > 2 && isLeapYear(dt.year)) {
        days++;
    }

    // Dni bieżącego miesiąca
    days += dt.day - 1;

    return days * 86400UL
         + dt.hour * 3600UL
         + dt.minute * 60UL
         + dt.second;
}

// ==========================================
// POBIERANIE UNIX TIMESTAMP UTC
// ==========================================

bool getUtcTimestamp(
    Inkplate &display,
    uint32_t &timestamp
) {

    RtcDateTime dt;

    if (!readRtcDateTime(display, dt)) {
        return false;
    }

    timestamp = dateToUnixUtc(dt);

    return true;
}

// ==========================================
// INICJALIZACJA
// ==========================================

void initTimeManager(Inkplate &display) {

    Serial.println();
    Serial.println("================================");
    Serial.println("TIME MANAGER");
    Serial.println("================================");

    printRtcDateTime(display);
}

// ==========================================
// DIAGNOSTYKA
// ==========================================

void printRtcDateTime(Inkplate &display) {

    RtcDateTime now;

    if (!readRtcDateTime(display, now)) {

        Serial.println(
            "RTC: brak poprawnej daty lub godziny."
        );

        return;
    }

    Serial.printf(
        "Data UTC: %02u.%02u.%04u\n",
        now.day,
        now.month,
        now.year
    );

    Serial.printf(
        "Godzina UTC: %02u:%02u:%02u\n",
        now.hour,
        now.minute,
        now.second
    );
}
