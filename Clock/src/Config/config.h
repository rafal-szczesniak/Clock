
#ifndef CONFIG_H
#define CONFIG_H

// Inkplate 5 V2
#define DISPLAY_LANDSCAPE true

// Aktualizacja zegara
#define CLOCK_UPDATE_INTERVAL 1000UL

// Format 24-godzinny
#define TIME_FORMAT_24H true

// Strefa czasowa i automatyczna zmiana czasu
#define TIME_ZONE "CET-1CEST,M3.5.0/2,M10.5.0/3"

// Podzial ekranu
#define CLOCK_AREA_RATIO 0.67f
#define WEATHER_AREA_RATIO 0.33f

// Rzeczywista rozdzielczosc Inkplate 5 V2
#define DISPLAY_WIDTH 1280
#define DISPLAY_HEIGHT 720

// RTC pracuje w UTC
#define RTC_TIMEZONE_UTC true

// ==========================================
// WIFI - ACCESS POINT
// ==========================================

#define WIFI_AP_SSID "InkplateClock"
#define WIFI_AP_PASSWORD "InkClock_2026!"

// ==========================================
// WIFI - ROUTER (STA)
// ==========================================

// Na razie brak polaczenia z routerem.
// Mozna uzupelnic pozniej.
#define WIFI_STA_SSID ""
#define WIFI_STA_PASSWORD ""

#endif
