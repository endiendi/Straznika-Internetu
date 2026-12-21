#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>
#include <IPAddress.h>

struct Config
{
    unsigned long pingInterval = 60000;
    int failLimit = 6;
    bool recoveryProceduresV2 = false;
    unsigned long routerOffTime = 60000;
    unsigned long baseBootTime = 150000;
    unsigned long noWiFiInitialTimeout = 300000;
    String host1 = "8.8.8.8";
    String host2 = "1.1.1.1";
    String manualGatewayIP = "";
    bool watchdogEnabled = true;
    bool darkMode = false;

    int pinRelay = D1;
    bool relayActiveHigh = false;
    int pinRelayBackup = D2;
    int pinRed = D6;
    int pinGreen = D7;
    int pinBlue = D8;
    int pinButton = D5;
    int ledBrightness = 128;
    String adminUser = "admin";
    String adminPass = "admin";

    bool enableBackupNetwork = false;
    int backupNetworkFailLimit = 5;
    unsigned long backupNetworkRetryInterval = 600000;
    bool backupNetworkActive = false;
    int backupNetworkFailCount = 0;

    int totalResets = 0;
    int totalResetsEver = 0;
    int resetDefault = 0;
    int resetWdt = 0;
    int resetException = 0;
    int resetSoftWdt = 0;
    int resetSoft = 0;
    int resetDeepSleep = 0;
    int resetExt = 0;
    int routerResetCount = 0;
};

extern Config config;
extern const char *CONFIG_FILE;

bool saveConfig();
bool loadConfig();
bool isValidIP(String ip);
bool isValidGatewayIP(const String &ip);
IPAddress selectGatewayIP(const String &manualIP, const IPAddress &detectedIP);

#endif
