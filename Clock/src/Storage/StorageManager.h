#ifndef STORAGE_MANAGER_H
#define STORAGE_MANAGER_H

#include "Inkplate.h"
#include "../Time/TimeManager.h"
#include "../Config/WeatherData.h"

#include <stddef.h>

// ==========================================
// OBSLUGA REKORDOW HISTORII 7 DNI
// ==========================================

typedef void (*WeatherRecordCallback)(
    const RtcDateTime &dateTime,
    float temperature,
    float humidity,
    void* context
);

typedef void (*BatteryRecordCallback)(
    const RtcDateTime &dateTime,
    float voltage,
    void* context
);

// ==========================================
// INICJALIZACJA
// ==========================================

bool initStorageManager(Inkplate &display);

// ==========================================
// ZAPIS POMIAROW
// ==========================================

bool appendWeatherRecord(
    const RtcDateTime &dateTime,
    float temperature,
    float humidity
);

// ==========================================
// OSTATNIA SYNCHRONIZACJA CZASU
// ==========================================

bool saveLastTimeUpdate(
    const RtcDateTime &dateTime,
    const char* source = "MANUAL"
);

bool readLastTimeUpdate(
    char* buffer,
    size_t bufferSize
);

// ==========================================
// STATUS KARTY
// ==========================================

bool isStorageReady();

// Usuwa wyłącznie pliki Measurements_YYYY-MM.csv i czyści statystyki pogodowe w RAM.
bool clearWeatherHistory(WeatherData &data);

// Historia napięcia akumulatora.
bool appendBatteryVoltageRecord(const RtcDateTime &dateTime, float voltage);
bool clearBatteryVoltageHistory();

// ==========================================
// ODCZYT HISTORII 24 GODZIN
// ==========================================

bool loadWeatherHistory(WeatherData &data);

// ==========================================
// ODCZYT HISTORII 7 DNI
// ==========================================

bool forEachWeatherRecordLast7Days(
    WeatherRecordCallback callback,
    void* context
);

// Odczyt rekordow pogodowych z dowolnego przedzialu czasu (sekundy od 01.01.2000 UTC).
bool forEachWeatherRecordInRange(
    int64_t startSeconds,
    int64_t endSeconds,
    WeatherRecordCallback callback,
    void* context
);

// Odczyt rekordow napiecia z dowolnego przedzialu czasu (sekundy od 01.01.2000 UTC).
bool forEachBatteryVoltageRecordInRange(
    int64_t startSeconds,
    int64_t endSeconds,
    BatteryRecordCallback callback,
    void* context
);

#endif