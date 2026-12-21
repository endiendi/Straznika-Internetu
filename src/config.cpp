#include "config.h"
#include <ArduinoJson.h>
#include <LittleFS.h>

Config config;
const char *CONFIG_FILE = "/config.json";

bool saveConfig()
{
    JsonDocument doc;
    doc["pingInterval"] = config.pingInterval;
    doc["failLimit"] = config.failLimit;
    doc["recoveryProceduresV2"] = config.recoveryProceduresV2;
    doc["routerOffTime"] = config.routerOffTime;
    doc["baseBootTime"] = config.baseBootTime;
    doc["noWiFiInitialTimeout"] = config.noWiFiInitialTimeout;
    doc["host1"] = config.host1;
    doc["host2"] = config.host2;
    doc["manualGatewayIP"] = config.manualGatewayIP;
    doc["watchdogEnabled"] = config.watchdogEnabled;
    doc["darkMode"] = config.darkMode;
    doc["pinRelay"] = config.pinRelay;
    doc["relayActiveHigh"] = config.relayActiveHigh;
    doc["pinRelayBackup"] = config.pinRelayBackup;
    doc["pinRed"] = config.pinRed;
    doc["pinGreen"] = config.pinGreen;
    doc["pinBlue"] = config.pinBlue;
    doc["pinButton"] = config.pinButton;
    doc["ledBrightness"] = config.ledBrightness;
    doc["adminUser"] = config.adminUser;
    doc["adminPass"] = config.adminPass;
    doc["enableBackupNetwork"] = config.enableBackupNetwork;
    doc["backupNetworkFailLimit"] = config.backupNetworkFailLimit;
    doc["backupNetworkRetryInterval"] = config.backupNetworkRetryInterval;
    doc["totalResets"] = config.totalResets;
    doc["totalResetsEver"] = config.totalResetsEver;
    doc["resetDefault"] = config.resetDefault;
    doc["resetWdt"] = config.resetWdt;
    doc["resetException"] = config.resetException;
    doc["resetSoftWdt"] = config.resetSoftWdt;
    doc["resetSoft"] = config.resetSoft;
    doc["resetDeepSleep"] = config.resetDeepSleep;
    doc["resetExt"] = config.resetExt;
    doc["routerResetCount"] = config.routerResetCount;

    const char *tempFile = "/config.json.tmp";
    File file = LittleFS.open(tempFile, "w");
    if (!file)
    {
        Serial.println("[CONFIG] Nie mozna otworzyc pliku tymczasowego");
        return false;
    }
    size_t written = serializeJson(doc, file);
    file.flush();
    bool ok = written == measureJson(doc) && file.getWriteError() == 0;
    file.close();
    if (!ok || !LittleFS.rename(tempFile, CONFIG_FILE))
    {
        Serial.println("[CONFIG] Nie udalo sie zapisac konfiguracji");
        LittleFS.remove(tempFile);
        return false;
    }
    return true;
}

bool loadConfig()
{
    if (!LittleFS.exists(CONFIG_FILE))
    {
        Serial.println("[CONFIG] Brak konfiguracji - zapisywanie ustawien domyslnych");
        return saveConfig();
    }
    File file = LittleFS.open(CONFIG_FILE, "r");
    if (!file)
    {
        Serial.println("[CONFIG] Nie mozna otworzyc konfiguracji");
        return false;
    }
    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, file);
    file.close();
    if (error)
    {
        Serial.println("[CONFIG] Nieprawidlowy plik konfiguracji");
        return false;
    }

    config.pingInterval = doc["pingInterval"] | config.pingInterval;
    config.failLimit = doc["failLimit"] | config.failLimit;
    config.recoveryProceduresV2 = doc["recoveryProceduresV2"] | false;
    config.routerOffTime = doc["routerOffTime"] | config.routerOffTime;
    config.baseBootTime = doc["baseBootTime"] | config.baseBootTime;
    config.noWiFiInitialTimeout = doc["noWiFiInitialTimeout"] | config.noWiFiInitialTimeout;
    config.host1 = doc["host1"] | "8.8.8.8";
    config.host2 = doc["host2"] | "1.1.1.1";
    config.manualGatewayIP = doc["manualGatewayIP"] | "";
    config.watchdogEnabled = doc["watchdogEnabled"] | true;
    config.darkMode = doc["darkMode"] | false;
    config.pinRelay = doc["pinRelay"] | D1;
    config.relayActiveHigh = doc["relayActiveHigh"] | false;
    config.pinRelayBackup = doc["pinRelayBackup"] | D2;
    config.pinRed = doc["pinRed"] | D6;
    config.pinGreen = doc["pinGreen"] | D7;
    config.pinBlue = doc["pinBlue"] | D8;
    config.pinButton = doc["pinButton"] | D5;
    config.ledBrightness = doc["ledBrightness"] | 128;
    config.adminUser = doc["adminUser"] | "admin";
    config.adminPass = doc["adminPass"] | "admin";
    config.enableBackupNetwork = doc["enableBackupNetwork"] | false;
    config.backupNetworkFailLimit = doc["backupNetworkFailLimit"] | 5;
    config.backupNetworkRetryInterval = doc["backupNetworkRetryInterval"] | 600000UL;
    config.totalResets = doc["totalResets"] | 0;
    config.totalResetsEver = doc["totalResetsEver"] | 0;
    config.resetDefault = doc["resetDefault"] | 0;
    config.resetWdt = doc["resetWdt"] | 0;
    config.resetException = doc["resetException"] | 0;
    config.resetSoftWdt = doc["resetSoftWdt"] | 0;
    config.resetSoft = doc["resetSoft"] | 0;
    config.resetDeepSleep = doc["resetDeepSleep"] | 0;
    config.resetExt = doc["resetExt"] | 0;
    config.routerResetCount = doc["routerResetCount"] | 0;

    // Jednorazowa migracja wcześniej agresywnych domyślnych progów.
    if (!config.recoveryProceduresV2)
    {
        if (config.failLimit == 3)
            config.failLimit = 6;
        if (config.noWiFiInitialTimeout == 60000UL)
            config.noWiFiInitialTimeout = 300000UL;
        config.recoveryProceduresV2 = true;
        saveConfig();
    }

    if (config.pingInterval == 0 || config.routerOffTime == 0 || config.baseBootTime == 0 ||
        config.noWiFiInitialTimeout == 0 || config.backupNetworkRetryInterval == 0 ||
        config.failLimit <= 0 || config.backupNetworkFailLimit <= 0 ||
        !isValidIP(config.host1) || !isValidIP(config.host2) ||
        !isValidGatewayIP(config.manualGatewayIP))
    {
        Serial.println("[CONFIG] Nieprawidlowe parametry - konfiguracja zachowana");
        return false;
    }
    return true;
}

bool isValidIP(String ip)
{
    int dots = 0;
    int digits = 0;
    int value = 0;
    for (char c : ip)
    {
        if (c == '.')
        {
            if (digits == 0 || value > 255)
                return false;
            dots++;
            digits = 0;
            value = 0;
        }
        else if (c >= '0' && c <= '9')
        {
            if (++digits > 3)
                return false;
            value = value * 10 + c - '0';
        }
        else
            return false;
    }
    return dots == 3 && digits > 0 && value <= 255;
}

bool isValidGatewayIP(const String &ip)
{
    if (ip.length() == 0)
        return true;
    IPAddress parsed;
    return isValidIP(ip) && parsed.fromString(ip.c_str()) && parsed != IPAddress(0, 0, 0, 0);
}

IPAddress selectGatewayIP(const String &manualIP, const IPAddress &detectedIP)
{
    if (manualIP.length() == 0)
        return detectedIP;
    IPAddress parsed(0, 0, 0, 0);
    if (isValidGatewayIP(manualIP))
        parsed.fromString(manualIP.c_str());
    return parsed;
}
