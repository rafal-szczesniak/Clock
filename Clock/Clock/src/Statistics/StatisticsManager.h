#ifndef STATISTICS_MANAGER_H
#define STATISTICS_MANAGER_H

#include "../Config/WeatherData.h"

// Inicjalizacja modulu statystyk.
void initStatisticsManager();

// Obliczanie MIN/MAX z rzeczywistych rekordow ostatnich 7 dni.
void calculateWeatherStatistics(WeatherData &data);

#endif
