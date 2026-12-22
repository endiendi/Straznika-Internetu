#include "watchdog.h"
#include "app_globals.h"
#include "config.h"
#include "constants.h"
#include "recovery_timing.h"
#include "WiFiConfig.h"
#include <ESP8266Ping.h>
#include <ESP8266WiFi.h>
#include <LittleFS.h>
#include <lwip/etharp.h>

namespace
{
    const unsigned long RECONNECT_INTERVAL_MS = 30000UL;
    const unsigned long RESET_RETRY_INTERVAL_MS = 30UL * 60UL * 1000UL;

    unsigned long relayOffStartTime = 0;
    unsigned long relayOffDuration = 0;
    int resetRelayPin = 0;
    int resetRelayOnLevel = LOW;
    bool resetFromSimulation = false;
    bool wifiWasConnected = false;
    bool wifiMissing = false;
    bool internetRecoveryPending = false;
    unsigned long lastReconnectAttempt = 0;
    bool reconnectStarted = false;
    bool waitingForDisconnect = false;
    int nextNetworkIndex = 0;
    int primaryFailures = 0;
    bool tryingPrimary = false;
    unsigned long primaryProbeStart = 0;
    unsigned long lastBackupProbe = 0;
    StartupWifiRecovery startupWifiRecovery;
    InternetStability internetStability;

    bool simulationActive()
    {
        return simPingFail || simNoWiFi;
    }

    void noteInternetFailure()
    {
        internetRecoveryPending = true;
        uint32_t stableMs;
        if (internetStability.failure(millis(), stableMs) && stableMs > 0)
            logEvent("STABILNOSC: przerwa po " + String(stableMs / 1000) + " s bez wykrytych bledow");
    }

    String gatewayArpEntry(const IPAddress &gateway)
    {
        for (size_t i = 0; i < ARP_TABLE_SIZE; i++)
        {
            ip4_addr_t *address = nullptr;
            netif *interface = nullptr;
            eth_addr *mac = nullptr;
            if (etharp_get_entry(i, &address, &interface, &mac) &&
                address && interface && mac && IPAddress(*address) == gateway)
            {
                char result[32];
                snprintf(result, sizeof(result), "%02X:%02X:%02X:%02X:%02X:%02X@%c%c%u",
                         mac->addr[0], mac->addr[1], mac->addr[2],
                         mac->addr[3], mac->addr[4], mac->addr[5],
                         interface->name[0], interface->name[1],
                         static_cast<unsigned int>(interface->num));
                return String(result);
            }
        }
        return "BRAK";
    }

    void setBackupRelay(bool on)
    {
        digitalWrite(config.pinRelayBackup,
                     on ? (config.relayActiveHigh ? HIGH : LOW)
                        : (config.relayActiveHigh ? LOW : HIGH));
        pinMode(config.pinRelayBackup, OUTPUT);
    }

    void connectNetworkType(int type)
    {
        int index = znajdzWlaczonaSiec(tablica, wielkoscTablicy, type, nextNetworkIndex);
        if (index < 0)
            return;
        if (WiFi.getMode() == WIFI_AP)
            WiFi.mode(WIFI_AP_STA);
        WiFi.begin(tablica[index].ssid.c_str(), tablica[index].pass.c_str());
        nextNetworkIndex = (index + 1) % wielkoscTablicy;
        lastReconnectAttempt = millis();
        reconnectStarted = true;
    }

    void reconnectToSelectedNetwork()
    {
        if (!WiFi.disconnect(false, false))
            logEvent("WIFI: Nie udalo sie rozpoczac rozlaczenia");
        lastReconnectAttempt = millis();
        waitingForDisconnect = true;
        internetAvailable = false;
        statusMsg = "Przelaczanie sieci WiFi";
        wifiWasConnected = false;
        wifiMissing = false;
        noWiFiStartTime = 0;
        lastPingTime = millis() - config.pingInterval - 1;
        nextNetworkIndex = 0;
        reconnectStarted = false;
    }

    void startBackup()
    {
        startupWifiRecovery.cancel();
        setBackupRelay(true);
        config.backupNetworkActive = true;
        config.backupNetworkFailCount = 0;
        tryingPrimary = false;
        lastBackupProbe = millis();
        backupRouterBootStartTime = millis();
        failCount = 0;
        logEvent("BACKUP: Proba polaczenia z siecia rezerwowa");
        reconnectToSelectedNetwork();
    }

    void returnToBackup()
    {
        tryingPrimary = false;
        lastBackupProbe = millis();
        failCount = 0;
        logEvent("BACKUP: Siec glowna niedostepna - powrot do rezerwowej");
        reconnectToSelectedNetwork();
        requestReset("primaryStillUnavailable");
    }

    void finishPrimaryProbe()
    {
        setBackupRelay(false);
        config.backupNetworkActive = false;
        tryingPrimary = false;
        primaryFailures = 0;
        logEvent("BACKUP: Internet wrocil w sieci glownej");
    }

    void noteInternetSuccess()
    {
        bool recoveryAlreadyLogged = tryingPrimary;
        if (tryingPrimary)
            finishPrimaryProbe();
        if (!config.backupNetworkActive)
        {
            primaryFailures = 0;
            if (totalResets > 0)
            {
                logEvent("Internet wrocil po awarii (Resety: " + String(totalResets) + ")");
                recoveryAlreadyLogged = true;
                totalResets = 0;
                config.totalResets = 0;
                if (!saveConfig())
                    logEvent("BLAD ZAPISU LICZNIKOW PO POWROCIE INTERNETU");
            }
        }
        if (!simulationActive() && internetRecoveryPending)
        {
            if (!recoveryAlreadyLogged)
                logEvent("Internet wrocil po awarii");
            internetRecoveryPending = false;
        }
        if (!simulationActive())
        {
            uint32_t duration;
            bool recovered;
            if (internetStability.success(millis(), duration, recovered))
            {
                if (recovered)
                    logEvent("STABILNOSC: przerwa wykryta przez " + String(duration / 1000) + " s");
                else
                    logEvent("STABILNOSC: brak wykrytych przerw przez " + String(duration / 1000) + " s");
            }
        }
        failCount = 0;
        config.backupNetworkFailCount = 0;
        internetAvailable = true;
        statusMsg = config.backupNetworkActive ? "Internet OK - siec rezerwowa" : "Internet OK";
        ledOK();
        if (!simulationActive() && simStatus.startsWith("Symulacja zakończona"))
            simStatus = "Symulacja zakończona - internet potwierdzony";
    }

    bool resetCooldownActive()
    {
        return resetCooldownRemaining(millis(), lastResetTime, RESET_RETRY_INTERVAL_MS,
                                      lastResetTime != 0 ? 1 : 0) > 0;
    }
}

void startStartupWifiRecovery()
{
    startupWifiRecovery.start(millis());
    internetRecoveryPending = true;
}

bool sprawdzInternet()
{
    if (simPingFail)
        return false;
    static bool previousPingFailed = false;
    wl_status_t statusBefore = WiFi.status();
    IPAddress gateway = selectGatewayIP(config.manualGatewayIP, WiFi.gatewayIP());
    String arpBefore = gatewayArpEntry(gateway);
    unsigned long startedAt = millis();
    bool gatewayReachable = gateway != IPAddress(0, 0, 0, 0) &&
                            Ping.ping(gateway, 3);
    unsigned long gatewayTime = millis() - startedAt;
    startedAt = millis();
    bool host1Reachable = Ping.ping(config.host1.c_str(), 3);
    unsigned long host1Time = millis() - startedAt;
    startedAt = millis();
    bool host2Reachable = Ping.ping(config.host2.c_str(), 3);
    unsigned long host2Time = millis() - startedAt;
    bool internetReachable = host1Reachable || host2Reachable;
    bool firstPingFailure = !internetReachable && !previousPingFailed;
    if (firstPingFailure ||
        (internetReachable && previousPingFailed))
    {
        logEvent("PING_DIAG: " + String(internetReachable ? "powrot" : "pierwszy blad") +
                 " ESP=" + WiFi.localIP().toString() +
                 " status=" + String(static_cast<int>(statusBefore)) + "/" +
                 String(static_cast<int>(WiFi.status())) +
                 " tryb=" + String(static_cast<int>(WiFi.getMode())) +
                 " sleep=" + String(static_cast<int>(WiFi.getSleepMode())) +
                 " heap=" + String(ESP.getFreeHeap()) +
                 " arp=" + arpBefore + "/" + gatewayArpEntry(gateway) +
                 " brama=" + String(gatewayReachable ? "OK" : "BRAK") + "/" + String(gatewayTime) +
                 "ms host1=" + String(host1Reachable ? "OK" : "BRAK") + "/" + String(host1Time) +
                 "ms host2=" + String(host2Reachable ? "OK" : "BRAK") + "/" + String(host2Time) + "ms");
    }
    if (firstPingFailure)
    {
        WiFiClient client;
        client.setTimeout(1500);
        bool gatewayTcp = gateway != IPAddress(0, 0, 0, 0) && client.connect(gateway, 80);
        client.stop();
        IPAddress host;
        bool numericHost = host.fromString(config.host2);
        bool hostTcp = numericHost && client.connect(host, 443);
        client.stop();
        logEvent("TCP_DIAG: brama:80=" + String(gatewayTcp ? "OK" : "BRAK") +
                 " " + config.host2 + ":443=" +
                 String(!numericHost ? "POMINIETO" : hostTcp ? "OK" : "BRAK"));
    }
    previousPingFailed = !internetReachable;
    if (internetReachable)
    {
        lastPingMs = Ping.averageTime();
        return true;
    }
    logEvent("PING: brama=" + String(gatewayReachable ? "OK" : "BRAK") +
             " IP=" + gateway.toString() +
             (config.manualGatewayIP.length() ? " (recznie)" : " (auto)") +
             " RSSI=" + String(WiFi.RSSI()) + " dBm " +
             config.host1 + "=" + String(host1Reachable ? "OK" : "BRAK") + " " +
             config.host2 + "=" + String(host2Reachable ? "OK" : "BRAK"));
    return false;
}

void monitorInternetConnection()
{
    if (routerResetInProgress)
        return;

    if (simulationActive())
        internetStability.reset();

    bool primaryConfigured = znajdzWlaczonaSiec(tablica, wielkoscTablicy, 0) >= 0;
    bool backupConfigured = config.enableBackupNetwork &&
                            znajdzWlaczonaSiec(tablica, wielkoscTablicy, 1) >= 0;

    if (!primaryConfigured)
        startupWifiRecovery.cancel();
    else if (!config.backupNetworkActive && !simulationActive() &&
             WiFi.status() == WL_CONNECTED && startupWifiRecovery.connected())
    {
        routerBootStartTime = millis();
        failCount = 0;
        primaryFailures = 0;
        uruchommDNS();
        logEvent("WiFi polaczone po opoznionym starcie - oczekiwanie na internet");
    }

    if (config.backupNetworkActive &&
        (!config.enableBackupNetwork || (!backupConfigured && WiFi.status() != WL_CONNECTED)))
    {
        setBackupRelay(false);
        config.backupNetworkActive = false;
        tryingPrimary = false;
        logEvent("BACKUP: Siec rezerwowa wylaczona");
        if (primaryConfigured)
            reconnectToSelectedNetwork();
    }

    if (!config.watchdogEnabled)
    {
        internetStability.reset();
        if (WiFi.status() != WL_CONNECTED &&
            (!reconnectStarted || millis() - lastReconnectAttempt >= RECONNECT_INTERVAL_MS))
            connectNetworkType(config.backupNetworkActive ? 1 : 0);
        internetAvailable = false;
        statusMsg = "Watchdog wylaczony";
        return;
    }

    if (!primaryConfigured && !backupConfigured && WiFi.status() != WL_CONNECTED)
    {
        internetStability.reset();
        internetAvailable = false;
        statusMsg = "Brak wlaczonej sieci WiFi - tryb konfiguracji";
        return;
    }

    if (!primaryConfigured && backupConfigured && !config.backupNetworkActive &&
        WiFi.status() != WL_CONNECTED && !simulationActive())
        startBackup();

    if (config.backupNetworkActive && backupConfigured && !tryingPrimary && primaryConfigured &&
        millis() - backupRouterBootStartTime >= config.baseBootTime &&
        !simulationActive() && millis() - lastBackupProbe >= config.backupNetworkRetryInterval)
    {
        tryingPrimary = true;
        primaryProbeStart = millis();
        failCount = 0;
        logEvent("BACKUP: Sprawdzanie sieci glownej");
        reconnectToSelectedNetwork();
    }

    if (tryingPrimary)
    {
        unsigned long probeDuration = config.noWiFiInitialTimeout;
        if (probeDuration < config.baseBootTime)
            probeDuration = config.baseBootTime;
        if (probeDuration < config.pingInterval * 2UL)
            probeDuration = config.pingInterval * 2UL;
        if (millis() - primaryProbeStart >= probeDuration)
        {
            returnToBackup();
            if (routerResetInProgress)
                return;
        }
    }

    const int networkType = config.backupNetworkActive && !tryingPrimary ? 1 : 0;
    bool wifiConnected = WiFi.status() == WL_CONNECTED;
    if (waitingForDisconnect)
    {
        if (wifiConnected)
        {
            if (millis() - lastReconnectAttempt >= RECONNECT_INTERVAL_MS)
            {
                lastReconnectAttempt = millis();
                if (!WiFi.disconnect(false, false))
                    logEvent("WIFI: Nie udalo sie ponowic rozlaczenia");
            }
            return;
        }
        waitingForDisconnect = false;
    }
    if (!wifiConnected && (!reconnectStarted ||
                           millis() - lastReconnectAttempt >= RECONNECT_INTERVAL_MS))
    {
        connectNetworkType(networkType);
        wifiConnected = WiFi.status() == WL_CONNECTED;
    }

    bool connected = wifiConnected && !simNoWiFi;
    if (connected && !wifiWasConnected)
        lastPingTime = millis() - config.pingInterval - 1;
    wifiWasConnected = connected;

    unsigned long bootStart = config.backupNetworkActive && !tryingPrimary
                                  ? backupRouterBootStartTime
                                  : routerBootStartTime;
    bool inGracePeriod = bootStart != 0 && millis() - bootStart < config.baseBootTime;

    if (connected)
    {
        wifiMissing = false;
        noWiFiStartTime = 0;
        if (millis() - lastPingTime < config.pingInterval)
            return;
        lastPingTime = millis();
        if (sprawdzInternet())
        {
            noteInternetSuccess();
            return;
        }
        if (!simulationActive())
            noteInternetFailure();
        internetAvailable = false;
        ledFail();
        if (inGracePeriod)
        {
            statusMsg = "Router startuje - oczekiwanie na internet";
            return;
        }
        failCount++;
        if (!simulationActive() && !config.backupNetworkActive)
            primaryFailures++;
        else if (config.backupNetworkActive && !tryingPrimary)
            config.backupNetworkFailCount++;
        statusMsg = "Brak internetu (" + String(failCount) + "/" + String(config.failLimit) + ")";
        if (failCount == 1 || failCount == config.failLimit)
            logEvent("Blad polaczenia (" + String(failCount) + "/" + String(config.failLimit) + ")");
    }
    else
    {
        if (!simulationActive())
            noteInternetFailure();
        internetAvailable = false;
        ledFail();
        if (!simulationActive() && startupWifiRecovery.waiting(millis()))
        {
            statusMsg = "Oczekiwanie na WiFi po uruchomieniu";
            return;
        }
        if (inGracePeriod)
        {
            wifiMissing = false;
            noWiFiStartTime = 0;
            statusMsg = "Router startuje - oczekiwanie na WiFi";
            return;
        }
        if (!wifiMissing)
        {
            wifiMissing = true;
            noWiFiStartTime = millis();
            lastPingTime = millis();
            logEvent(simNoWiFi && wifiConnected ? "SYMULACJA: Wykryto brak WiFi" : "Utracono polaczenie WiFi");
        }
        if (millis() - lastPingTime >= config.pingInterval)
        {
            lastPingTime = millis();
            if (!simulationActive() && !config.backupNetworkActive)
                primaryFailures++;
            else if (config.backupNetworkActive && !tryingPrimary)
                config.backupNetworkFailCount++;
        }
        statusMsg = "Brak polaczenia z WiFi";
    }

    if (!simulationActive() && !config.backupNetworkActive && backupConfigured &&
        primaryFailures >= config.backupNetworkFailLimit)
    {
        startBackup();
        return;
    }

    if (!primaryConfigured || tryingPrimary || (config.backupNetworkActive && !simulationActive()))
        return;

    unsigned long wifiTimeout = simNoWiFi ? SIM_NO_WIFI_TIMEOUT_MS : config.noWiFiInitialTimeout;
    bool failureDue = failureRequiresReset(connected, wifiMissing, millis(), noWiFiStartTime,
                                           wifiTimeout, failCount, config.failLimit);
    if (failureDue)
    {
        if (resetCooldownActive())
        {
            unsigned long remaining = resetCooldownRemaining(millis(), lastResetTime, RESET_RETRY_INTERVAL_MS, 1);
            statusMsg = "Oczekiwanie przed kolejnym resetem: " + String(remaining / 1000) + "s";
        }
        else
        {
            if (connected)
            {
                requestReset(("internetFail; bledy=" + String(failCount) + "/" +
                              String(config.failLimit) + "; RSSI=" + String(WiFi.RSSI()) + " dBm")
                                 .c_str());
            }
            else
            {
                unsigned long missingFor = noWiFiStartTime == 0
                                               ? 0
                                               : millis() - noWiFiStartTime;
                requestReset(("noWiFiTimeout; brakWiFi=" + String(missingFor / 1000) +
                              "s; RSSI=" + String(WiFi.RSSI()) + " dBm")
                                 .c_str());
            }
        }
    }
}

void serviceRouterReset()
{
    if (!routerResetInProgress || !routerOffTimeElapsed(millis(), relayOffStartTime, relayOffDuration))
        return;
    digitalWrite(resetRelayPin, resetRelayOnLevel);
    routerResetInProgress = false;
    routerBootStartTime = millis();
    lastResetTime = routerBootStartTime;
    wifiMissing = false;
    noWiFiStartTime = 0;
    failCount = 0;
    wifiWasConnected = false;
    lastPingTime = millis() - config.pingInterval - 1;
    statusMsg = "Router startuje - oczekiwanie na internet";
    logEvent("Zasilanie routera przywrocone - oczekiwanie na internet");
    if (resetFromSimulation)
    {
        simPingFail = false;
        simNoWiFi = false;
        simResetCount = 0;
        simStatus = "Symulacja zakończona - sprawdzanie rzeczywistego połączenia";
        logEvent("Symulacja zakonczona po resecie - sprawdzanie polaczenia");
        resetFromSimulation = false;
    }
}

void resetMonitoringState()
{
    wifiMissing = false;
    noWiFiStartTime = 0;
    failCount = 0;
    wifiWasConnected = false;
    lastPingTime = millis() - config.pingInterval - 1;
}

void requestReset(const char *reason)
{
    if (routerResetInProgress || resetCooldownActive())
        return;
    logEvent(String("REQUEST_RESET: ") + reason);
    wykonajReset();
}

void wykonajReset()
{
    if (routerResetInProgress)
        return;
    startupWifiRecovery.cancel();
    resetFromSimulation = simulationActive();
    if (!resetFromSimulation)
        noteInternetFailure();
    totalResets++;
    totalResetsEver++;
    config.totalResets = totalResets;
    config.totalResetsEver = totalResetsEver;
    config.routerResetCount++;
    routerResetInProgress = true;
    internetAvailable = false;
    ledFail();
    statusMsg = "Trwa reset routera";
    logEvent("RESET RUTERA (Total: " + String(totalResets) + ")");
    if (!saveConfig())
        logEvent("BLAD ZAPISU LICZNIKOW RESETU");
    resetRelayPin = config.pinRelay;
    resetRelayOnLevel = config.relayActiveHigh ? LOW : HIGH;
    relayOffDuration = config.routerOffTime;
    relayOffStartTime = millis();
    digitalWrite(resetRelayPin, config.relayActiveHigh ? HIGH : LOW);
}

void handleButtonPress()
{
    static bool pressed = false;
    static unsigned long pressStart = 0;
    bool down = digitalRead(config.pinButton) == LOW;
    if (down && !pressed)
    {
        pressed = true;
        pressStart = millis();
    }
    else if (!down && pressed)
    {
        pressed = false;
        unsigned long duration = millis() - pressStart;
        if (duration < 50)
            return;
        if (duration > 10000)
        {
            logEvent("PRZYCISK: Przywracanie ustawien fabrycznych");
            LittleFS.remove(CONFIG_FILE);
            LittleFS.remove(WIFI_CONFIG_FILES);
            LittleFS.remove("/wifi_config.txt");
            LittleFS.remove("/wifi_config.txt.bak");
            LittleFS.remove(LOG_FILE);
            ESP.restart();
        }
        else if (duration > 3000)
        {
            uruchomAP();
            uruchommDNS();
            statusMsg = "Tryb konfiguracyjny";
        }
        else
            wykonajReset();
    }
}
