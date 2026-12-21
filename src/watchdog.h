#ifndef WATCHDOG_H
#define WATCHDOG_H

#include <Arduino.h>

extern int failCount;
extern int totalResets;
extern int totalResetsEver;
extern unsigned long lastPingTime;
extern unsigned long lastResetTime;
extern int lastPingMs;
extern String statusMsg;
extern int simResetCount;
extern bool routerResetInProgress;
extern bool internetAvailable;
extern unsigned long routerBootStartTime;
extern unsigned long backupRouterBootStartTime;

void monitorInternetConnection();
void startStartupWifiRecovery();
bool sprawdzInternet();
void resetMonitoringState();
void requestReset(const char *reason);
void wykonajReset();
void serviceRouterReset();
void handleButtonPress();

#endif
