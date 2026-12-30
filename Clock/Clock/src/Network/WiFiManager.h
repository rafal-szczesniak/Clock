#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

#include <Arduino.h>

enum WiFiStatus {
    WIFI_STATUS_OFF,
    WIFI_STATUS_AP,
    WIFI_STATUS_STA,
    WIFI_STATUS_AP_STA
};

void initWiFiManager();
void handleWiFiManager();

bool startWiFiAP();
void stopWiFiAP();

WiFiStatus getWiFiStatus();
const char* getWiFiStatusText();

bool isWiFiAPActive();
bool isWiFiSTAConnected();
bool isWiFiAPClientConnected();

String getWiFiAPSSID();
String getWiFiSTA_SSID();
bool saveWiFiAPConfiguration(const String& ssid, const String& password);
bool saveWiFiSTAConfiguration(const String& ssid, const String& password, bool useDhcp, const String& ip, const String& mask, const String& gateway, const String& dns1, const String& dns2);
bool getWiFiSTAStaticConfig(bool& useDhcp, String& ip, String& mask, String& gateway, String& dns1, String& dns2);
bool startWiFiSTA();
void stopWiFiSTA();
bool isWiFiSTAEnabled();
bool startWiFiScan();
void finishWiFiScan();
int getWiFiScanStatus();
int getWiFiScanNetworkCount();
bool getWiFiScanNetwork(int index, String& ssid, int& rssi, int& encryption);

#endif
