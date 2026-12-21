#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266Ping.h>
#include <ESP8266WebServer.h>
#include <DNSServer.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <time.h>
#include <Updater.h>
#include <elapsedMillis.h>
#include <user_interface.h>
#include "WiFiConfig.h" // Własna biblioteka WiFiConfig
#include "config.h"
#include "diag.h"
#include "constants.h"
#include "recovery_timing.h"
#include "version.h"
#include "webserver.h"
#include "watchdog.h"
#include "led_state.h"
#include "serial_handler.h" // Obsługa poleceń Serial Monitor

// Ustawienie nazwy sieciowej urządzenia (adres: http://straznik.local)
const char *NAZWA_ESP = "straznik";

// UWAGA: Definicje Config config i CONFIG_FILE znajdują się teraz w config.cpp

// --- ZMIENNE GLOBALNE ---
// Zmienne NOINIT przetrwają ESP.restart(), ale zresetują się po odłączeniu zasilania.
uint32_t noInitMagic __attribute__((section(".noinit")));
int totalResets __attribute__((section(".noinit")));
int totalResetsEver __attribute__((section(".noinit")));
uint32_t crashCounterMagic __attribute__((section(".noinit")));
unsigned int consecutiveCrashes __attribute__((section(".noinit")));
int failCount = 0;
unsigned long lastPingTime = 0;
unsigned long lastResetTime = 0;                // Czas ostatniego resetu
unsigned long noWiFiStartTime = 0;              // Czas rozpoczęcia braku WiFi
int lastPingMs = 0;
String statusMsg = "Oczekiwanie...";
bool simPingFail = false;
bool simNoWiFi = false;
int simResetCount = 0;                       // Licznik resetów podczas symulacji
String simStatus = "";                       // Szczegółowy status symulacji
bool routerResetInProgress = false;          // Flaga blokująca watchdog podczas resetu routera
bool internetAvailable = false;
unsigned long routerBootStartTime = 0;       // Czas gdy router się ostatnio włączył (dla grace period)
unsigned long backupRouterBootStartTime = 0; // Czas gdy router backup się włączył (dla grace period backup)

unsigned long lastSessionActivity = 0;
bool isSessionActive = false;
bool safeMode = false;

// Forward declaration - logEvent used by recordResetDiagnostics
const char *LOG_FILE = "/events.log";
void logEvent(String msg);


static const char *resetReasonName(uint8_t reason)
{
  switch (reason)
  {
  case REASON_DEFAULT_RST:
    return "Power on";
  case REASON_WDT_RST:
    return "Hardware WDT";
  case REASON_EXCEPTION_RST:
    return "Exception";
  case REASON_SOFT_WDT_RST:
    return "Software WDT";
  case REASON_SOFT_RESTART:
    return "Soft restart";
  case REASON_DEEP_SLEEP_AWAKE:
    return "Deep-sleep wake";
  case REASON_EXT_SYS_RST:
    return "External reset";
  default:
    return "Unknown";
  }
}

static String formatEpochTime(time_t epoch)
{
  if (epoch <= 0)
    return "brak NTP";

  struct tm *tm = localtime(&epoch);
  char buf[32];
  if (tm)
  {
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", tm);
    return String(buf);
  }

  return "brak NTP";
}

static bool syncTimeOnStartup(unsigned long timeoutMs = 5000)
{
  unsigned long start = millis();
  while (millis() - start < timeoutMs)
  {
    time_t now = time(nullptr);
    if (now > 1600000000)
    {
      logEvent("NTP OK (startup): " + formatEpochTime(now));
      return true;
    }
    delay(200);
  }

  logEvent("NTP niedostepne przy starcie - logi w trybie UNSYNC");
  return false;
}

static void recordResetDiagnostics()
{
  rst_info *info = ESP.getResetInfoPtr();
  uint8_t reason = info ? info->reason : REASON_DEFAULT_RST;
  const char *reasonName = resetReasonName(reason);

  // Zwiększ licznik dla danej przyczyny
  switch (reason)
  {
  case REASON_DEFAULT_RST:
    config.resetDefault++;
    DIAG_PRINTF("[RESET_COUNTER] resetDefault++ → %d\n", config.resetDefault);
    break;
  case REASON_WDT_RST:
    config.resetWdt++;
    DIAG_PRINTF("[RESET_COUNTER] resetWdt++ → %d\n", config.resetWdt);
    break;
  case REASON_EXCEPTION_RST:
    config.resetException++;
    DIAG_PRINTF("[RESET_COUNTER] resetException++ → %d\n", config.resetException);
    break;
  case REASON_SOFT_WDT_RST:
    config.resetSoftWdt++;
    DIAG_PRINTF("[RESET_COUNTER] resetSoftWdt++ → %d\n", config.resetSoftWdt);
    break;
  case REASON_SOFT_RESTART:
    config.resetSoft++;
    DIAG_PRINTF("[RESET_COUNTER] resetSoft++ → %d\n", config.resetSoft);
    break;
  case REASON_DEEP_SLEEP_AWAKE:
    config.resetDeepSleep++;
    DIAG_PRINTF("[RESET_COUNTER] resetDeepSleep++ → %d\n", config.resetDeepSleep);
    break;
  case REASON_EXT_SYS_RST:
    config.resetExt++;
    DIAG_PRINTF("[RESET_COUNTER] resetExt++ → %d\n", config.resetExt);
    break;
  default:
    DIAG_PRINTF("[RESET_COUNTER] resetUnknown (reason=%d)\n", reason);
    break;
  }

  String msg = "Restart: ";
  msg += reasonName;
  logEvent(msg);

  // Zapisz zaktualizowane liczniki do flash (sporadyczne — na każdym starcie)
  saveConfig();
}

// Cookie-based authentication
String sessionToken = "";

// Funkcja generująca losowy token sesji
String generateToken()
{
  String token = "";
  const char alphanum[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
  for (int i = 0; i < 32; i++)
  {
    token += alphanum[random(62)];
  }
  return token;
}

// Funkcje saveConfig i loadConfig zostały przeniesione do config.cpp

// --- ZMIENNE ---

int ledBrightness() { return constrain(config.ledBrightness, 0, 255); }

// Śledź aktualny stan LED
static bool currentRed = false;
static bool currentGreen = false;
static bool currentBlue = false;
static int previewLedBrightness = -1;

int effectiveLedBrightness()
{
  return previewLedBrightness >= 0 ? previewLedBrightness : ledBrightness();
}

const char *currentLedColor()
{
  return ledColorForState(currentRed, currentGreen, currentBlue, effectiveLedBrightness());
}

void setLed(bool rOn, bool gOn, bool bOn)
{
  currentRed = rOn;
  currentGreen = gOn;
  currentBlue = bOn;
  // Przeliczenie jasności (ESP8266 PWM 0-1023)
  int pwmOn = map(effectiveLedBrightness(), 0, 255, 0, 1023);
  analogWrite(config.pinRed, rOn ? pwmOn : 0);
  analogWrite(config.pinGreen, gOn ? pwmOn : 0);
  analogWrite(config.pinBlue, bOn ? pwmOn : 0);
}

void refreshLed()
{
  // Odśwież LEDy z aktualnym stanem
  setLed(currentRed, currentGreen, currentBlue);
}

void setLedBrightnessPreview(int value)
{
  previewLedBrightness = constrain(value, 0, 255);
  refreshLed();
}

void clearLedBrightnessPreview()
{
  previewLedBrightness = -1;
  refreshLed();
}

void ledOK() { setLed(false, true, false); }
void ledFail() { setLed(true, false, false); }
void ledBlue() { setLed(false, false, true); }
void toggleBlue()
{
  static bool state = false;
  state = !state;
  setLed(false, false, state);
}

// logEvent moved to top as forward declaration
// (actual implementation stays here for completeness)

void logEvent(String msg)
{
  File rFile = LittleFS.open(LOG_FILE, "r");
  String content = "";
  if (rFile)
  {
    content = rFile.readString();
    rFile.close();
  }

  String timestamp;
  time_t now = time(nullptr);
  if (now > 1600000000)
  {
    // Mamy zsynchronizowany (lub oszacowany) czas kalendarzowy
    struct tm *timeinfo = localtime(&now);
    char timeStr[32];
    if (timeinfo)
    {
      strftime(timeStr, sizeof(timeStr), "[%Y-%m-%d %H:%M:%S] ", timeinfo);
      timestamp = String(timeStr);
    }
    else
    {
      timestamp = "[czas_nieznany] ";
    }
  }
  else
  {
    // Brak NTP: zapisz czas względny i oznacz brak synchronizacji
    timestamp = "[~" + String(millis() / 1000) + "s UNSYNC] ";
  }

  content += timestamp + msg + "\n";

  int lineCount = 0;
  for (unsigned int i = 0; i < content.length(); i++)
  {
    if (content[i] == '\n')
      lineCount++;
  }

  // Przechowuj maksymalnie 50 ostatnich zdarzeń
  while (lineCount > 50)
  {
    int firstNewLine = content.indexOf('\n');
    content = content.substring(firstNewLine + 1);
    lineCount--;
  }

  File wFile = LittleFS.open(LOG_FILE, "w");
  if (wFile)
  {
    wFile.print(content);
    wFile.close();
  }
}

bool checkAuth(bool quiet, bool refresh)
{
  // === DEBUG: Przełącznik wyłączający autoryzację ===
  if (DEBUG_SKIP_AUTH)
  {
    if (!quiet)
    {
      DIAG_PRINTLN("[AUTH] ⚠️ DEBUG MODE - Autoryzacja wyłączona (DEBUG_SKIP_AUTH=true)");
    }
    isSessionActive = true; // Symuluj aktywną sesję
    if (refresh)
      lastSessionActivity = millis();
    return true; // Zawsze zwróć true - pomiń logowanie
  }

  if (!quiet)
  {
    DIAG_PRINTLN("\n---------- checkAuth() START ----------");
    DIAG_PRINT("[AUTH] isSessionActive: ");
    DIAG_PRINTLN(isSessionActive ? "TRUE" : "FALSE");
  }

  // 1. Sprawdź czy przeglądarka wysłała ciasteczko
  if (server.hasHeader("Cookie"))
  {
    String cookie = server.header("Cookie");
    if (!quiet)
    {
      DIAG_PRINT("[AUTH] Cookie header: ");
      DIAG_PRINTLN(cookie);
    }

    // Sprawdź czy zawiera nasz token sesji
    String expectedCookie = String(COOKIE_NAME) + "=" + sessionToken;
    if (sessionToken.length() > 0 && cookie.indexOf(expectedCookie) != -1)
    {
      if (!quiet)
      {
        DIAG_PRINTLN("[AUTH] ✓ Valid session cookie found");
      }

      // Sprawdź timeout sesji
      unsigned long timeSinceActivity = millis() - lastSessionActivity;
      if (timeSinceActivity > SESSION_TIMEOUT_MS)
      {
        if (!quiet)
        {
          DIAG_PRINT("[AUTH] ✗ Session EXPIRED (");
          DIAG_PRINT(timeSinceActivity);
          DIAG_PRINTLN(" ms > timeout)");
        }
        isSessionActive = false;
        sessionToken = "";
        server.sendHeader("Location", "/login");
        server.sendHeader("Cache-Control", "no-cache");
        server.send(303);
        if (!quiet)
        {
          DIAG_PRINTLN("---------- checkAuth() END (expired) ----------\n");
        }
        return false;
      }

      // Sesja ważna - odśwież czas
      isSessionActive = true;
      if (refresh)
        lastSessionActivity = millis();
      if (!quiet)
      {
        DIAG_PRINTLN("[AUTH] Session refreshed");
        DIAG_PRINTLN("---------- checkAuth() END (valid) ----------\n");
      }
      return true;
    }
    else
    {
      if (!quiet)
      {
        DIAG_PRINTLN("[AUTH] ✗ Invalid or missing session token in cookie");
      }
    }
  }
  else
  {
    if (!quiet)
    {
      DIAG_PRINTLN("[AUTH] No Cookie header found");
    }
  }

  // 2. Brak ciasteczka lub niepoprawne - przekieruj na /login
  if (!quiet)
  {
    DIAG_PRINTLN("[AUTH] Redirecting to /login");
  }
  isSessionActive = false;
  server.sendHeader("Location", "/login");
  server.sendHeader("Cache-Control", "no-cache");
  server.send(303);
  if (!quiet)
  {
    DIAG_PRINTLN("---------- checkAuth() END (redirect) ----------\n");
  }
  return false;
}

// Wszystkie handlery (handleRoot, handleConfig, itp.) oraz logika Watchdoga
// zostały przeniesione do webserver.cpp i watchdog.cpp

#ifndef UNIT_TEST

void setup()
{
  // === KRYTYCZNE: Bezpieczny stan przekaźnika podczas rozruchu ===
  // Piny mogą przez ułamek sekundy być w stanie losowym, co mogłoby włączyć/wyłączyć router
  // Wymuszamy stan BEZPIECZNY (przekaźnik wyłączony) ZANIM cokolwiek innego
  pinMode(D1, OUTPUT); // Pin przekaźnika - NATYCHMIAST ustawić
  // Ustaw przekaźnik w stan bezpieczny zgodnie z config.relayActiveHigh
  digitalWrite(D1, config.relayActiveHigh ? LOW : HIGH); // Przekaźnik wyłączony (router bezpieczny)
  delayMicroseconds(10);                                 // Pewny margines

  Serial.begin(74880); // Zmniejszona prędkość = mniejszy bufor RAM
  delay(500);
  Serial.println("\n\n[SETUP] System startup...");
  Serial.println("[SETUP] Relay pin secured - router safe");
  // Uruchom system plików przed operacjami na plikach konfiguracyjnych
  if (!initLittleFS())
  {
    Serial.println("Blad inicjalizacji LittleFS. Restart ESP...");
    delay(3000);
    ESP.restart();
  }

  // --- WiFiConfig ---
  Serial.println("[SETUP] Loading configuration...");
  if (!loadConfig())
  {
    Serial.println("[SETUP] Blad konfiguracji; monitorowanie zatrzymane.");
    while (true)
      delay(1000);
  }
  const uint8_t resetReason = system_get_rst_info()->reason;
  Serial.print("[SETUP] Reset reason: ");
  Serial.println(resetReasonName(resetReason));
  Serial.print("[SETUP] Config loaded - ledBrightness=");
  Serial.println(config.ledBrightness);

  if (crashCounterMagic != NOINIT_MAGIC)
  {
    crashCounterMagic = NOINIT_MAGIC;
    consecutiveCrashes = 0;
  }
  if (resetReason == REASON_WDT_RST || resetReason == REASON_SOFT_WDT_RST ||
      resetReason == REASON_EXCEPTION_RST)
  {
    if (consecutiveCrashes < 5)
      consecutiveCrashes++;
  }
  else
    consecutiveCrashes = 0;
  safeMode = consecutiveCrashes >= 5;

  recordResetDiagnostics();

  // Obsługa pamięci NOINIT (zachowanie liczników po restarcie bez zapisu do Flash)
  if (noInitMagic != NOINIT_MAGIC)
  {
    // To jest "zimny start" (po braku zasilania) - inicjalizujemy zmienne
    totalResets = config.totalResets; // Wczytaj ostatnie znane z pliku (zazwyczaj 0)
    totalResetsEver = config.totalResetsEver;
    noInitMagic = NOINIT_MAGIC; // Ustaw znacznik
  }
  else
  {
    // To jest "ciepły start" (po ESP.restart()) - zachowujemy wartości z RAM
    // Aktualizujemy strukturę config, aby w razie zapisu przez WWW były aktualne
    config.totalResets = totalResets;
    config.totalResetsEver = totalResetsEver;

  }

  // === SANITY CHECK: totalResetsEver ===
  // Chronimy przed skorupowanymi/nieoczekiwanymi wartościami w pamięci NOINIT lub w config.json
  if (totalResetsEver < 0 || totalResetsEver > 1000000)
  {
    Serial.printf("[SETUP] Detected invalid totalResetsEver=%d — normalizing to stored config value=%d\n", totalResetsEver, config.totalResetsEver);
    // Ustaw bezpieczną wartość (max 1_000_000), jeśli config ma sensowną wartość użyj jej
    if (config.totalResetsEver >= 0 && config.totalResetsEver <= 1000000)
    {
      totalResetsEver = config.totalResetsEver;
    }
    else
    {
      totalResetsEver = 0;
    }
    config.totalResetsEver = totalResetsEver;
    saveConfig();
  }

  // Timestamps based on millis() cannot be reused after a restart.
  lastResetTime = totalResets > 0 ? millis() : 0;
  failCount = 0;
  noWiFiStartTime = 0;

  pinMode(config.pinRelay, OUTPUT);
  pinMode(config.pinRelayBackup, OUTPUT);
  pinMode(config.pinRed, OUTPUT);
  pinMode(config.pinGreen, OUTPUT);
  pinMode(config.pinBlue, OUTPUT);
  analogWriteRange(1023);                                                   // Ujednolicenie skali PWM
  pinMode(config.pinButton, INPUT_PULLUP);                                  // Przycisk z pull-up
  digitalWrite(config.pinRelay, config.relayActiveHigh ? LOW : HIGH);       // Przekaźnik główny wyłączony (router bezpieczny)
  digitalWrite(config.pinRelayBackup, config.relayActiveHigh ? LOW : HIGH); // Backup wyłączony przy starcie

  // Włączenie Hardware Watchdog (8 sekund)
  ESP.wdtEnable(8000);

  // Konfiguracja NTP z obsługą strefy czasowej i DST dla Polski
  configTime(0, 0, "pool.ntp.org");
  setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1); // Strefa czasowa: Warszawa
  tzset();
  logEvent(String("Start systemu - firmware ") + APP_VERSION);
  odczytajTabliceZPliku(WIFI_CONFIG_FILES);
  if (WiFi.getAutoConnect() && !WiFi.setAutoConnect(false))
    Serial.println("[WIFI] Nie udalo sie wylaczyc automatycznego laczenia przy starcie");
  WiFi.mode(WIFI_STA);
  if (!WiFi.setAutoReconnect(false))
    Serial.println("[WIFI] Nie udalo sie wylaczyc automatycznego ponawiania");
  WiFi.disconnect(false, false);
  config.backupNetworkActive = false;
  bool deferStartupAP = resetReason == REASON_DEFAULT_RST &&
                        znajdzWlaczonaSiec(tablica, wielkoscTablicy, 0) >= 0;
  if (safeMode)
  {
    WiFi.mode(WIFI_AP);
    uruchomAP();
    uruchommDNS();
    logEvent("SAFE_MODE: Piec kolejnych awarii ESP - automatyczne resety wstrzymane");
  }
  else
    PolaczZWiFi(tablica, toggleBlue, 0, !deferStartupAP);

  if (WiFi.status() != WL_CONNECTED)
  {
    if (!safeMode && deferStartupAP)
    {
      startStartupWifiRecovery();
      logEvent("WiFi niedostepne po wlaczeniu - oczekiwanie w trybie STA");
    }
    else
      Serial.println("Nie udalo sie polaczyc z WiFi. Uruchomiono AP.");
  }
  else
  {
    // PolaczZWiFi już zalogował szczegóły i uruchomił mDNS
    syncTimeOnStartup();
    lastPingTime = 0; // Wymuś ping natychmiast aby ustawić prawidłową diodę
  }

  // Konfiguracja zbierania nagłówków Cookie (wymagane dla session cookie)
  const char *headerkeys[] = {"Cookie"};
  size_t headerkeyssize = sizeof(headerkeys) / sizeof(char *);
  server.collectHeaders(headerkeys, headerkeyssize);
  DIAG_PRINTLN("[SETUP] Cookie headers collection enabled");

  setupWebServer(); // Konfiguracja serwera WWW z webserver.cpp

}

void loop()
{
  ESP.wdtFeed();
  serviceRouterReset();
  handleSerialCommands();
  updateMDNS();
  server.handleClient();
  if (safeMode)
  {
    ledFail();
    internetAvailable = false;
    statusMsg = "Tryb bezpieczny - zrestartuj ESP po sprawdzeniu przyczyny";
    return;
  }
  if (consecutiveCrashes > 0 && millis() >= 1200000UL)
    consecutiveCrashes = 0;
  if (!isSessionActive && (simPingFail || simNoWiFi))
  {
    simPingFail = false;
    simNoWiFi = false;
    simResetCount = 0;
    simStatus = "";
    logEvent("SYMULACJE WYLACZONE (Wygasniecie sesji)");
  }
  if (routerResetInProgress)
    return;
  handleButtonPress();
  if (routerResetInProgress)
    return;

  static unsigned long apLossStart = 0;
  static bool apLossLogged = false;
  bool runtimeWifiDisconnected = WiFi.status() != WL_CONNECTED &&
                                  WiFi.getMode() == WIFI_STA;
  if (runtimeWifiDisconnected)
  {
    if (apLossStart == 0)
    {
      apLossStart = millis();
      apLossLogged = false;
    }
    if (!apLossLogged)
    {
      logEvent("Brak polaczenia WiFi - oczekiwanie przed trybem konfiguracji");
      apLossLogged = true;
    }
  }
  else
  {
    apLossStart = 0;
    apLossLogged = false;
  }
  if (apActivationDue(runtimeWifiDisconnected, millis(), apLossStart, 600000UL))
  {
    uruchomAP();
    uruchommDNS();
    logEvent("WiFi: Tryb konfiguracji uruchomiony po 10 minutach braku polaczenia");
    apLossStart = 0;
  }
  monitorInternetConnection();

  static unsigned long apIdleStart = 0;
  if (WiFi.getMode() == WIFI_AP_STA && internetAvailable && WiFi.softAPgetStationNum() == 0)
  {
    if (apIdleStart == 0)
      apIdleStart = millis();
    else if (millis() - apIdleStart >= 300000UL)
    {
      WiFi.softAPdisconnect(true);
      WiFi.mode(WIFI_STA);
      apIdleStart = 0;
    }
  }
  else
    apIdleStart = 0;
}

#endif // UNIT_TEST