#ifndef WEB_SERVER_MANAGER_H
#define WEB_SERVER_MANAGER_H

#include "Inkplate.h"
#include "../Config/WeatherData.h"

void initWebServer(Inkplate &display, WeatherData &data);
void handleWebServer();

#endif
