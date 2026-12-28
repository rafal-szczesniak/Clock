#ifndef WEATHER_DATA_H
#define WEATHER_DATA_H

#include <stdint.h>

// 24 godziny przy pomiarze co 5 minut.
#define MAX_HISTORY_COUNT 288

struct WeatherData {

    // Aktualny pomiar
    float temperature = 0.0f;
    float humidity = 0.0f;
    bool measurementValid = false;

    // Statystyki z ostatnich 7 dni
    float tempMin = 0.0f;
    float tempMax = 0.0f;
    float humMin = 0.0f;
    float humMax = 0.0f;
    float tempAverage = 0.0f;
    float humAverage = 0.0f;

    // Znaczniki czasu MIN/MAX w formacie UTC YYYY-MM-DD HH:MM:SS.
    char tempMinTime[20] = "";
    char tempMaxTime[20] = "";
    char humMinTime[20] = "";
    char humMaxTime[20] = "";

    // Osobna dostepnosc statystyk: brak jednej zmiennej
    // nie uniewaznia statystyk drugiej.
    bool tempStatisticsValid = false;
    bool humStatisticsValid = false;

    // Zachowane pole zbiorcze dla zgodnosci z dotychczasowym kodem.
    bool statisticsValid = false;

    // Historia z ostatnich 24 godzin.
    // Indeksy tablic są ze sobą powiązane.
    float tempHistory[MAX_HISTORY_COUNT] = {};
    float humHistory[MAX_HISTORY_COUNT] = {};

    // Czas każdego pomiaru jako sekundy UTC od 01.01.2000.
    // Pozwala zachować rzeczywiste odstępy i wykrywać braki pomiarów.
    int64_t historyTimestamp[MAX_HISTORY_COUNT] = {};

    int historyCount = 0;

    // Czas ostatniej aktualizacji
    char lastUpdate[20] = "--:--";
};

#endif