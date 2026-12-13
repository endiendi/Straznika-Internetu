#include "WiFiConfig.h"

#if defined(ESP8266)
// ESP8266WebServer server(80);
#elif defined(ESP32)
// WebServer server(80);
#endif

const char *NAZWA_ESP __attribute__((weak)) = "mojeesp";                     // Domyślna wartość
const char *WIFI_CONFIG_FILES __attribute__((weak)) = "/wifi_config_v2.txt"; // Domyślna wartość
// extern const int wielkoscTablicy;
WiFiNetwork tablica[WIELKOSC_TABLICY];
// WiFiNetwork tablica[wielkoscTablicy];
bool uruchomTrybTestowy = false;

void updateMDNS()
{
#if defined(ESP8266)
    MDNS.update();
#elif defined(ESP32)
    // ESP32 nie wymaga okresowej aktualizacji mDNS
#endif
}

bool initLittleFS()
{
#if defined(ESP32)
    // Na ESP32 używamy parametru true, aby automatycznie sformatować system plików,
    // jeśli montowanie się nie powiedzie.
    if (!LittleFS.begin(true))
    {
        Serial.println("Nie udało się zainicjalizować LittleFS na ESP32.");
        return false;
    }
#elif defined(ESP8266)
    // Dla ESP8266 najpierw próbujemy zamontować LittleFS
    if (!LittleFS.begin())
    {
        Serial.println("Błąd inicjalizacji LittleFS. Formatowanie...");
        if (LittleFS.format() && LittleFS.begin())
        {
            Serial.println("LittleFS sformatowany i gotowy do użycia.");
        }
        else
        {
            Serial.println("Nie udało się zainicjalizować LittleFS.");
            return false;
        }
    }
#else
#error "Platforma nieobsługiwana!"
#endif
    return true;
}

void zapiszDoTablicy(const String &ssid, const String &pass, int networkType);
void wyczyscTablice(WiFiNetwork sieci[], int wielkoscTablicy);

int liczbaZajetychMiejscTablicy(WiFiNetwork sieci[], int maxSize)
{
    int licznik = 0;
    for (int i = 0; i < maxSize; i++)
    {
        if (sieci[i].ssid.length() > 0)
        {
            licznik++;
        }
    }
    return licznik;
}

int liczbaWlaczonychSieci(const WiFiNetwork sieci[], int maxSize)
{
    int count = 0;
    for (int i = 0; i < maxSize; i++)
        if (sieci[i].enabled && sieci[i].ssid.length() > 0)
            count++;
    return count;
}

int znajdzWlaczonaSiec(const WiFiNetwork sieci[], int maxSize, int networkType, int startIndex)
{
    if (maxSize <= 0 || startIndex < 0 || startIndex >= maxSize)
        return -1;
    for (int i = 0; i < maxSize; i++)
    {
        int idx = (startIndex + i) % maxSize;
        if (sieci[idx].enabled && sieci[idx].ssid.length() > 0 &&
            (networkType < 0 || sieci[idx].networkType == networkType))
            return idx;
    }
    return -1;
}

void uruchomAP()
{
    // Jeśli nie udało się połączyć z żadną siecią, uruchamiamy punkt AP
    Serial.println("Nie udało się połączyć z żadną siecią. Uruchamiam punkt AP.");
    WiFi.mode(WIFI_AP);
    WiFi.softAP("ESP8266_Config");
    WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));
    Serial.print("Punkt AP uruchomiony. Adres IP: ");
    Serial.println(WiFi.softAPIP());
}
void uruchommDNS()
{
    if (MDNS.begin(NAZWA_ESP))
    { // Tutaj podajesz nazwę urządzenia
        Serial.printf("mDNS uruchomione jako %s.local\n", NAZWA_ESP);
    }
}

void PolaczZWiFi(WiFiNetwork sieci[], void (*ledHandler)(), int filterNetworkType)
{
    if (!uruchomTrybTestowy)
    {
        Serial.println("\nŁączenie z WiFi...");

        bool polaczenieUdane = false;

        for (int i = 0; i < wielkoscTablicy; i++)
        {
            if (!sieci[i].enabled || sieci[i].ssid.length() == 0)
                continue;
            // Filtruj sieci wg typu, jeśli filterNetworkType != -1
            if (filterNetworkType >= 0 && sieci[i].networkType != filterNetworkType)
            {
                Serial.printf("Pomijam sieć %s (typ %d, szukam %d)\n", sieci[i].ssid.c_str(), sieci[i].networkType, filterNetworkType);
                continue;
            }

            const char *ssid = sieci[i].ssid.c_str();
            const char *password = sieci[i].pass.c_str();

            Serial.print("\nPróba połączenia z siecią: ");
            Serial.println(ssid);

            WiFi.begin(ssid, password);

            unsigned long startAttemptTime = millis();
            while (WiFi.status() != WL_CONNECTED)
            {
                if (millis() - startAttemptTime > 10000)
                { // Timeout po 10 sekundach
                    Serial.println("\nNie udało się połączyć z WiFi.");
                    break;
                }
                delay(500);
                Serial.print(".");
                if (ledHandler)
                    ledHandler();
            }
            if (WiFi.status() == WL_CONNECTED)
            {
                Serial.printf("\nDane sieci z którą się połączyło ssid %s hasło %s \n", ssid, password);
                if (!uaktualnijTablicePlik(ssid, password, sieci[i].networkType))
                    Serial.println("[WIFI] Nie udalo sie zapisac kolejnosci sieci");
                // zapiszDoTablicy(ssid, password);
                // zapiszTabliceDoPliku(WIFI_CONFIG_FILES, tablica);
                Serial.println("\nPołączono z WiFi!");
                Serial.print("Adres IP: ");
                Serial.println(WiFi.localIP());
                polaczenieUdane = true;
                uruchommDNS();
                break; // Jeśli połączenie się powiedzie, przerywamy pętlę
            }
        }
        if (!polaczenieUdane)
        {
            // Twórz AP tylko jeśli nie jesteśmy wymuszoną rezerwową siecią bez AP
            // (to będzie obsługiwane przez callera - glavni.cpp może sprawdzić backupNetworkActive)
            uruchomAP();
            uruchommDNS();
        }
    }
    else
    {
        Serial.println("\nTryb testowy, nie połączono z WiFi");
    }
}
bool uaktualnijTablicePlik(const String &ssid, const String &pass, int networkType)
{
    Serial.printf("[WiFiConfig] uaktualnijTablicePlik: SSID='%s', Type=%d\n", ssid.c_str(), networkType);
    WiFiNetwork previous[WIELKOSC_TABLICY];
    for (int i = 0; i < wielkoscTablicy; i++)
        previous[i] = tablica[i];
    zapiszDoTablicy(ssid, pass, networkType);
    if (zapiszTabliceDoPliku(WIFI_CONFIG_FILES, tablica))
        return true;
    for (int i = 0; i < wielkoscTablicy; i++)
        tablica[i] = previous[i];
    return false;
}
void zapiszDoTablicy(const String &ssid, const String &pass, int networkType)
{
    int liczbaZajetych = liczbaZajetychMiejscTablicy(tablica, wielkoscTablicy);
    int indexIstniejacy = -1;
    String ssidCopy = ssid;
    String passCopy = pass;
    if (ssid != "")
    {
        for (int i = 0; i < liczbaZajetych; i++)
        {
            if (tablica[i].ssid == ssid)
            {
                indexIstniejacy = i;
                // Serial.println("1");
                break;
            }
        }

        if (indexIstniejacy != -1)
        {
            bool enabled = tablica[indexIstniejacy].enabled;
            for (int i = indexIstniejacy; i > 0; i--)
            {
                tablica[i] = tablica[i - 1];
            }
            tablica[0].ssid = ssidCopy;
            tablica[0].pass = passCopy;
            tablica[0].networkType = networkType;
            tablica[0].enabled = enabled;
            // Serial.println("2");
            return;
        }

        if (liczbaZajetych == wielkoscTablicy)
        {
            for (int i = wielkoscTablicy - 1; i > 0; i--)
            {
                tablica[i] = tablica[i - 1];
                // Serial.println("3");
            }
        }
        else
        {
            for (int i = liczbaZajetych; i > 0; i--)
            {
                tablica[i] = tablica[i - 1];
                // Serial.println("4");
            }
            liczbaZajetych++;
        }

        tablica[0].ssid = ssidCopy;
        tablica[0].pass = passCopy;
        tablica[0].networkType = networkType;
        tablica[0].enabled = true;
        // Serial.println("5");
    }
}

void wyczyscPlik(const char *nazwaPliku)
{
    wyczyscTablice(tablica, wielkoscTablicy);
    File plik = LittleFS.open(nazwaPliku, "w");
    if (!plik)
    {
        Serial.println("Błąd zapisu pliku!");
        return;
    }
    plik.close();
    Serial.println("Plik wyczyszczony.");
}

void wyczyscTablice(WiFiNetwork sieci[], int wielkoscTablicy)
{
    for (int i = 0; i < wielkoscTablicy; i++)
    {
        // Ustawienie każdego elementu na wartości domyślne
        // sieci[i].ssid[0] = '\0'; // Pusty ciąg dla SSID
        // sieci[i].pass[0] = '\0'; // Pusty ciąg dla hasła
        sieci[i].ssid = "";
        sieci[i].pass = "";
        sieci[i].networkType = 0;
        sieci[i].enabled = true;
    }
    Serial.println("Tablica wyczyszczona.");
}

bool zapiszTabliceDoPliku(const char *nazwaPliku, WiFiNetwork sieci[])
{
    String tempPath = String(nazwaPliku) + ".tmp";
    File plik = LittleFS.open(tempPath, "w");
    if (!plik)
    {
        Serial.println("Błąd zapisu pliku!");
        return false;
    }
    bool ok = true;
    for (int i = 0; i < wielkoscTablicy; i++)
    {
        if (sieci[i].ssid.length() == 0)
            continue;
        String metadata = String(sieci[i].networkType) + "," + (sieci[i].enabled ? "1" : "0");
        ok = plik.println(sieci[i].ssid) == sieci[i].ssid.length() + 2 && ok;
        ok = plik.println(sieci[i].pass) == sieci[i].pass.length() + 2 && ok;
        ok = plik.println(metadata) == metadata.length() + 2 && ok;
    }
    plik.flush();
    ok = ok && plik.getWriteError() == 0;
    plik.close();
    if (!ok || !LittleFS.rename(tempPath.c_str(), nazwaPliku))
    {
        Serial.println("Błąd zapisu konfiguracji WiFi!");
        LittleFS.remove(tempPath);
        return false;
    }
    Serial.println("Tablica zapisana.");
    return true;
}

void trim(String &str)
{
    str.trim();
}

void odczytajTabliceZPliku(const char *nazwaPliku)
{
    // 1. Próba odczytu nowego pliku (v2)
    if (LittleFS.exists(nazwaPliku))
    {
        File plik = LittleFS.open(nazwaPliku, "r");
        if (plik)
        {
            wyczyscTablice(tablica, wielkoscTablicy);
            int liczbaZajetych = 0;
            while (plik.available() && liczbaZajetych < wielkoscTablicy)
            {
                String ssid = plik.readStringUntil('\n');
                ssid.trim();
                if (ssid.length() == 0)
                    continue;

                tablica[liczbaZajetych].ssid = ssid;

                tablica[liczbaZajetych].pass = plik.readStringUntil('\n');
                tablica[liczbaZajetych].pass.trim();

                String typeStr = plik.readStringUntil('\n');
                typeStr.trim();
                tablica[liczbaZajetych].networkType = typeStr.toInt();
                int separator = typeStr.indexOf(',');
                if (separator < 0)
                    tablica[liczbaZajetych].enabled = true;
                else
                {
                    String enabledStr = typeStr.substring(separator + 1);
                    tablica[liczbaZajetych].enabled = enabledStr == "1";
                    if (enabledStr != "0" && enabledStr != "1")
                        Serial.println("Nieprawidłowy stan sieci WiFi - sieć wyłączona");
                }

                liczbaZajetych++;
            }
            plik.close();
            Serial.println("Wczytano konfigurację WiFi (v2).");
            return;
        }
    }

    // 2. Fallback: Sprawdź stary plik (v1) i wykonaj migrację
    const char *oldFile = "/wifi_config.txt";
    if (LittleFS.exists(oldFile))
    {
        Serial.println("Wykryto stary plik konfiguracji (v1). Migracja do v2...");
        File plik = LittleFS.open(oldFile, "r");
        if (plik)
        {
            wyczyscTablice(tablica, wielkoscTablicy);
            int liczbaZajetych = 0;
            while (plik.available() && liczbaZajetych < wielkoscTablicy)
            {
                String ssid = plik.readStringUntil('\n');
                ssid.trim();
                if (ssid.length() == 0)
                    continue;

                tablica[liczbaZajetych].ssid = ssid;

                tablica[liczbaZajetych].pass = plik.readStringUntil('\n');
                tablica[liczbaZajetych].pass.trim();

                // Stary format: brak typu, ustawiamy domyślny (0 = Główna)
                tablica[liczbaZajetych].networkType = 0;

                liczbaZajetych++;
            }
            plik.close();

            // Zapisz w nowym formacie
            if (!zapiszTabliceDoPliku(nazwaPliku, tablica))
            {
                Serial.println("Blad zapisu podczas migracji WiFi - stary plik zachowany.");
                return;
            }

            // Zmień nazwę starego pliku (backup)
            LittleFS.rename(oldFile, "/wifi_config.txt.bak");

            Serial.println("Migracja zakończona sukcesem.");
            return;
        }
    }

    Serial.println("Brak zapisanych sieci WiFi (lub błąd odczytu).");
}
