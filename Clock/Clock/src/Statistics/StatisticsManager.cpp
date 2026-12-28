#include "StatisticsManager.h"

#include "../Storage/StorageManager.h"

#include <Arduino.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

// ==========================================
// DANE STATYSTYK
// ==========================================

struct StatisticsContext {
    WeatherData* data;
    double tempSum = 0.0;
    double humSum = 0.0;
    uint32_t tempCount = 0;
    uint32_t humCount = 0;
};

static void formatRecordTime(const RtcDateTime& dt, char* output, size_t size) {
    snprintf(output, size, "%04u-%02u-%02u %02u:%02u:%02u",
             (unsigned)dt.year, (unsigned)dt.month, (unsigned)dt.day,
             (unsigned)dt.hour, (unsigned)dt.minute, (unsigned)dt.second);
}

// ==========================================
// ODBIOR REKORDOW Z OSTATNICH 7 DNI
// ==========================================

static void collectWeatherRecord(
    const RtcDateTime& dateTime,
    float temperature,
    float humidity,
    void* context
) {
    StatisticsContext* statistics =
        static_cast<StatisticsContext*>(context);

    if (statistics == nullptr || statistics->data == nullptr)
        return;

    WeatherData& data = *statistics->data;

    // Temperatura jest oceniana niezaleznie od wilgotnosci.
    if (isfinite(temperature) &&
        temperature >= -100.0f &&
        temperature <= 150.0f) {

        char timestamp[20];
        formatRecordTime(dateTime, timestamp, sizeof(timestamp));

        statistics->tempSum += temperature;
        statistics->tempCount++;

        if (!data.tempStatisticsValid) {
            data.tempMin = temperature;
            data.tempMax = temperature;
            strncpy(data.tempMinTime, timestamp, sizeof(data.tempMinTime) - 1);
            strncpy(data.tempMaxTime, timestamp, sizeof(data.tempMaxTime) - 1);
            data.tempStatisticsValid = true;
        } else {
            if (temperature < data.tempMin) {
                data.tempMin = temperature;
                strncpy(data.tempMinTime, timestamp, sizeof(data.tempMinTime) - 1);
            }

            if (temperature > data.tempMax) {
                data.tempMax = temperature;
                strncpy(data.tempMaxTime, timestamp, sizeof(data.tempMaxTime) - 1);
            }
        }
    }

    // Wilgotnosc jest oceniana niezaleznie od temperatury.
    if (isfinite(humidity) &&
        humidity >= 0.0f &&
        humidity <= 100.0f) {

        char timestamp[20];
        formatRecordTime(dateTime, timestamp, sizeof(timestamp));

        statistics->humSum += humidity;
        statistics->humCount++;

        if (!data.humStatisticsValid) {
            data.humMin = humidity;
            data.humMax = humidity;
            strncpy(data.humMinTime, timestamp, sizeof(data.humMinTime) - 1);
            strncpy(data.humMaxTime, timestamp, sizeof(data.humMaxTime) - 1);
            data.humStatisticsValid = true;
        } else {
            if (humidity < data.humMin) {
                data.humMin = humidity;
                strncpy(data.humMinTime, timestamp, sizeof(data.humMinTime) - 1);
            }

            if (humidity > data.humMax) {
                data.humMax = humidity;
                strncpy(data.humMaxTime, timestamp, sizeof(data.humMaxTime) - 1);
            }
        }
    }
}

// ==========================================
// INICJALIZACJA
// ==========================================

void initStatisticsManager() {
    // Moduł nie wymaga dodatkowych zasobow.
}

// ==========================================
// STATYSTYKI OSTATNICH 7 DNI
// ==========================================

void calculateWeatherStatistics(WeatherData &data) {

    data.tempMin = 0.0f;
    data.tempMax = 0.0f;
    data.humMin = 0.0f;
    data.humMax = 0.0f;

    data.tempStatisticsValid = false;
    data.humStatisticsValid = false;
    data.statisticsValid = false;
    data.tempAverage = 0.0f;
    data.humAverage = 0.0f;
    data.tempMinTime[0] = '\0';
    data.tempMaxTime[0] = '\0';
    data.humMinTime[0] = '\0';
    data.humMaxTime[0] = '\0';

    StatisticsContext context;
    context.data = &data;

    bool readSucceeded = forEachWeatherRecordLast7Days(
        collectWeatherRecord,
        &context
    );

    if (context.tempCount > 0) {
        data.tempAverage = (float)(context.tempSum / context.tempCount);
    }
    if (context.humCount > 0) {
        data.humAverage = (float)(context.humSum / context.humCount);
    }

    data.statisticsValid =
        data.tempStatisticsValid && data.humStatisticsValid;

    Serial.printf(
        "StatisticsManager: odczyt 7 dni: %s\n",
        readSucceeded ? "OK" : "BLAD"
    );

    Serial.printf(
        "StatisticsManager: temperatura %s, wilgotnosc %s\n",
        data.tempStatisticsValid ? "OK" : "BRAK DANYCH",
        data.humStatisticsValid ? "OK" : "BRAK DANYCH"
    );

    if (data.tempStatisticsValid) {
        Serial.printf(
            "Temperatura MIN=%.1f MAX=%.1f C\n",
            data.tempMin,
            data.tempMax
        );
    }

    if (data.humStatisticsValid) {
        Serial.printf(
            "Wilgotnosc MIN=%.1f MAX=%.1f %%\n",
            data.humMin,
            data.humMax
        );
    }
}
