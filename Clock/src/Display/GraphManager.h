#ifndef GRAPH_MANAGER_H
#define GRAPH_MANAGER_H

#include "Inkplate.h"
#include "../Config/WeatherData.h"

void initGraphManager();
void drawGraph(Inkplate &display, const WeatherData &data);

#endif
