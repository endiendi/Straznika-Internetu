#include "webserver.h"
#include "watchdog.h" // Dołączenie watchdog.h daje dostęp do zmiennych statusowych (failCount, itp.)
#include "config.h"
#include "constants.h"
#include "app_globals.h" // Centralne extern deklaracje
#include <ESP8266WebServer.h>
#include <WiFiClientSecure.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include <time.h>
#include <Updater.h>
#include "WiFiConfig.h"  // Własna biblioteka WiFiConfig
#include "html_common.h" // Zunifikowany system HTML/CSS/JS
#include "diag.h"
#include "version.h"
#include "html_form_helpers.h"   // Helpery do generowania formantów HTML
#include "simple_config.h"
void handleFactoryReset();       // Deklaracja funkcji
void handleReboot();             // Deklaracja funkcji
void handleSaveBrightness();     // Deklaracja funkcji - zapisuje jasność do Flash
void handleSimPingFail();        // Deklaracja funkcji symulacji awarii ping
void handleLoginPage();          // Formularz logowania
void handleLoginSubmit();        // Weryfikacja logowania
void handleDownloadLogs();       // Pobranie pliku logów
void handleClearLogs();          // Czyszczenie logów zdarzeń
void handleClearResetCounters(); // Czyszczenie liczników resetów
void handleWiFiPage();           // Strona konfiguracji WiFi
void handleListWiFi();           // Zwraca listę zapisanych sieci (JSON)
void handleSetWiFiEnabled();
void handleLedStatus();

// Pozostałe funkcje i zmienne (tablica, uaktualnijTablicePlik itp.) są dostępne dzięki #include "WiFiConfig.h"

ESP8266WebServer server(80);
static bool otaUploadSucceeded = false;
static bool otaStarted = false;
static String otaError;

void setupWebServer()
{
    server.on("/", handleRoot);
    server.on("/login", HTTP_GET, handleLoginPage);
    server.on("/login", HTTP_POST, handleLoginSubmit);
    server.on("/reset", handleManualReset);
    server.on("/reboot", handleReboot);
    server.on("/config", showSimpleConfig);
    server.on("/wifi", handleWiFiPage);
    server.on("/clearlogs", handleClearLogs);
    server.on("/clearresetcounters", handleClearResetCounters);
    server.on("/saveconfig", HTTP_POST, handleSaveConfig);
    server.on("/addwifi", HTTP_POST, handleAddWiFi);
    server.on("/listwifi", HTTP_GET, handleListWiFi);
    server.on("/setwifienabled", HTTP_POST, handleSetWiFiEnabled);
    server.on("/removewifi", HTTP_POST, handleRemoveWiFi);
    server.on("/manualconfig", handleManualConfig);
    server.on("/logout", handleLogout);
    server.on("/factoryreset", handleFactoryReset);
    server.on("/update", HTTP_GET, handleUpdatePage);
    server.on("/update", HTTP_POST, handleUpdateResult, handleUpdateUpload);
    server.on("/test/pingfail", handleSimPingFail);
    server.on("/test/nowifi", handleSimNoWiFi);
    server.on("/test/stop", handleStopSim);
    server.on("/setbrightness", handleSetBrightness);
    server.on("/savebrightness", handleSaveBrightness);
    server.on("/ledstatus", HTTP_GET, handleLedStatus);
    server.on("/downloadlogs", handleDownloadLogs);
    server.begin();
}

void handleRoot()
{
    sendHtmlHeader(server, "Strażnik Internetu", config.darkMode);

    String html = F("</head><body");
    html += F(" onload=\"initTheme()\"");
    html += F("><div class='container'>");
    html.reserve(2048);

    // Przełącznik trybu ciemnego
    html += F("<div style='display:flex; justify-content:flex-end; align-items:center; gap:20px;'>");
    html += F("<div class='switch-wrap'><span>Tryb ciemny (tylko ta strona)</span><label class='switch'><input type='checkbox' id='themeSwitch' onchange='toggleTheme(this.checked)'");
    if (config.darkMode)
        html += F(" checked");
    html += F("><span class='slider'></span></label></div></div>");

    html += F("<h1>Strażnik Internetu</h1>");

    // Sekcja Statusu
    html += F("<div class='section'><h2>Status</h2>");

    if (internetAvailable && WiFi.status() == WL_CONNECTED && !routerResetInProgress)
    {
        html += F("<div class='alert alert-ok'><b>INTERNET DOSTĘPNY</b></div>");
    }
    else
    {
        html += F("<div class='alert alert-bad'><b>INTERNET NIEPOTWIERDZONY</b></div>");
    }

    html += F("<p>Ostatni Ping: <b>");
    html += lastPingMs;
    html += F(" ms</b></p>");
    html += F("<p>Liczba resetów routera: <b>");
    html += totalResets;
    html += F("</b></p>");
    html += F("<p>Komunikat: <span class='status-msg'>");
    html += statusMsg;
    html += F("</span></p>");
    html += F("<p>Czas pracy (Uptime): <b>");
    html += (millis() / 1000 / 60);
    html += F(" min</b></p>");

    // Status Sieci Rezerwowej (Backup Network) - v1.1.2+
    if (config.enableBackupNetwork)
    {
        html += F("<p>Sieć rezerwowa: <b style='");
        if (config.backupNetworkActive)
            html += "color:#ff9800;"; // Pomarańczowy = rezerwowa
        else
            html += "color:#4caf50;"; // Zielony = główna
        html += F("'>");
        html += (config.backupNetworkActive ? "AKTYWNA (Backup)" : "Wyłączona (Główna)");
        html += F("</b></p>");

        if (config.backupNetworkActive)
        {
            html += F("<p>Błędy backupu: <b>");
            html += config.backupNetworkFailCount;
            html += F("/");
            html += config.backupNetworkFailLimit;
            html += F("</b></p>");
        }
    }

    html += F("</div>"); // Koniec sekcji Status

    // Sekcja Zdarzeń
    html += F("<div class='section'><h2>Ostatnie zdarzenia</h2>");
    html += F("<div style='background:var(--inp); padding:10px; border:1px solid var(--brd); border-radius:5px; max-height:200px; overflow-y:auto; font-family:monospace; font-size:0.9em;'>");
    File logFile = LittleFS.open(LOG_FILE, "r");
    if (logFile)
    {
        // Przechowuj tylko ostatnie 8 wpisów w buforze pierścieniowym (mniej Stringów = mniej RAM)
        const int maxShow = 8;
        String last[maxShow];
        int count = 0;
        while (logFile.available())
        {
            String line = logFile.readStringUntil('\n');
            if (line.length() == 0)
                continue;
            last[count % maxShow] = line;
            count++;
        }
        logFile.close();

        int toShow = (count < maxShow) ? count : maxShow;
        int start = (count >= maxShow) ? (count % maxShow) : 0;
        for (int i = 0; i < toShow; i++)
        {
            String line = last[(start + i) % maxShow];
            String lower = line;
            lower.toLowerCase();
            String cls = "log-entry";
            if (lower.indexOf("blad") >= 0 || lower.indexOf("reset") >= 0 || lower.indexOf("brak") >= 0 || lower.indexOf("ota") >= 0)
            {
                cls += " critical";
            }
            html += "<div class='" + cls + "'>" + escapeHtml(line) + "</div>";
        }
    }
    else
    {
        html += F("Brak logów.");
    }
    html += F("</div>");
    html += F("</div>"); // Koniec sekcji Zdarzenia

    // Sekcja Akcji
    html += F("<div class='section'><h2>Akcje</h2>");
    html += F("<div style='display:flex; justify-content:center; gap:12px;'>");
    html += F("<a href='/config'><button>Konfiguracja</button></a>");
    html += F("<a href='/'><button class='btn-grey'>Odśwież</button></a>");
    html += F("</div></div>");

    // Stopka z wersją oprogramowania (kontener jak w konfiguracji)
    html += F("<div class='section' style='text-align:center; border-top:1px solid var(--brd); padding-top:16px; color:#777; font-size:0.9em;'>Wersja oprogramowania: <b>");
    html += APP_VERSION;
    html += F("</b></div>");

    html += F("</div></body></html>");

    server.sendContent(html);
    server.sendContent(""); // Koniec transmisji
}

void handleManualReset()
{
    if (!checkAuth())
    {
        return;
    }
    if (routerResetInProgress)
    {
        server.send(409, "text/plain", "Reset routera jest juz w toku");
        return;
    }
    Serial.println("RĘCZNY RESET ROUTERA!");
    logEvent("RECZNY RESET ROUTERA");

    wykonajReset();
    int totalTime = (config.routerOffTime + config.baseBootTime) / 1000;
    String message = "Router jest resetowany. Wyłączenie na " + String(config.routerOffTime / 1000) + "s.";
    sendCountdownPage(server, "🔌 Reset routera", message.c_str(), totalTime, "/", config.darkMode);
}

void handleClearLogs()
{
    if (!checkAuth())
        return;
    File file = LittleFS.open(LOG_FILE, "w");
    if (file)
        file.close(); // Otwarcie w trybie "w" czyści plik
    redirectTo(server, "/");
}

void handleClearResetCounters()
{
    if (!checkAuth())
        return;

    // Wyczyść wszystkie liczniki resetów w config i RAM
    config.resetDefault = 0;
    config.resetWdt = 0;
    config.resetException = 0;
    config.resetSoftWdt = 0;
    config.resetSoft = 0;
    config.resetDeepSleep = 0;
    config.resetExt = 0;
    config.routerResetCount = 0;
    config.totalResetsEver = 0;
    config.totalResets = 0;

    // Zmienne RAM (globalne)
    totalResets = 0;
    totalResetsEver = 0;
    failCount = 0;
    resetMonitoringState();

    if (saveConfig())
    {
        logEvent("LICZNIKI RESETOW WYCZYSCZONE");
        Serial.println(F("✅ [CLEAR_COUNTERS] Wszystkie liczniki resetów wyczyszczone"));
    }
    else
    {
        Serial.println(F("❌ [CLEAR_COUNTERS] Błąd przy zapisie konfiguracji"));
    }

    redirectTo(server, "/");
}

void handleDownloadLogs()
{
    if (!checkAuth())
        return;
    File file = LittleFS.open(LOG_FILE, "r");
    if (!file)
    {
        server.send(404, "text/plain", "Brak logów");
        return;
    }

    server.sendHeader("Content-Type", "text/plain; charset=utf-8");
    server.sendHeader("Content-Disposition", "attachment; filename=events.log");
    server.setContentLength(file.size());
    server.send(200);

    while (file.available())
    {
        String line = file.readStringUntil('\n');
        server.sendContent(line + "\n");
    }
    file.close();
    server.sendContent("");
}

void handleLogout()
{
    DIAG_PRINTLN(F("\n========== handleLogout START =========="));
    DIAG_PRINT(F("[LOGOUT] Session Active BEFORE logout: "));
    DIAG_PRINTLN(isSessionActive ? "TRUE" : "FALSE");

    isSessionActive = false;
    lastSessionActivity = 0;
    sessionToken = "";

    DIAG_PRINTLN(F("[LOGOUT] Session destroyed on server"));

    String deleteCookie = String(COOKIE_NAME) + "=deleted; Path=/; Expires=Thu, 01 Jan 1970 00:00:00 GMT";
    server.sendHeader("Set-Cookie", deleteCookie);
    redirectTo(server, "/");

    DIAG_PRINTLN(F("[LOGOUT] Cookie deleted, redirecting to /"));
    DIAG_PRINTLN(F("========== handleLogout END ==========\n"));
}

// --- SYMULACJA AWARII PING ---
void handleSimPingFail()
{
    if (!checkAuth())
        return;
    if (routerResetInProgress)
    {
        server.send(409, "text/plain", "Reset routera jest juz w toku");
        return;
    }
    simNoWiFi = false;
    simPingFail = true;
    resetMonitoringState();
    simStatus = "Rozpoczęto symulację awarii Ping - oczekiwanie na wykrycie...";
    Serial.println("Uruchomiono symulacje awarii Ping");
    logEvent("Uruchomiono symulacje awarii Ping");
    server.keepAlive(false);
    redirectTo(server, "/config");
}

void handleSimNoWiFi()
{
    if (!checkAuth())
        return;
    if (routerResetInProgress)
    {
        server.send(409, "text/plain", "Reset routera jest juz w toku");
        return;
    }
    simPingFail = false;
    simNoWiFi = true;
    resetMonitoringState();
    simStatus = "Rozpoczęto symulację braku WiFi - oczekiwanie na timeout (60s)...";
    Serial.println("Uruchomiono symulacje braku WiFi");
    logEvent("Uruchomiono symulacje braku WiFi");
    server.keepAlive(false);
    redirectTo(server, "/config");
}

void handleStopSim()
{
    if (!checkAuth())
        return;

    bool wasActive = (simPingFail || simNoWiFi);
    simPingFail = simNoWiFi = false;

    if (wasActive)
    {
        simStatus = "Symulacja zakończona - oczekiwanie na test połączenia";
        Serial.println("Symulacja zakończona - oczekiwanie na test połączenia");
        logEvent("SYMULACJA: Zakonczono recznie");
        resetMonitoringState();
    }
    else
    {
        simStatus = "";
        Serial.println("Symulacje nie były aktywne");
    }

    server.keepAlive(false);
    redirectTo(server, "/config");
}

// --- STRONA KONFIGURACYJNA ---
void handleSaveConfig()
{
    if (!checkAuth())
        return;

    if (server.method() != HTTP_POST)
    {
        server.send(405, "text/plain", "Method Not Allowed");
        return;
    }

    Serial.println("[WEBSERVER] Received config save request");

    Config previous = config;
    Config updated = config;
    if (!parseSimpleConfig(server, updated))
        return;
    config = updated;

    // Zapis do pamięci Flash
    if (!saveConfig())
    {
        config = previous;
        sendErrorPage(server, "❌ Błąd zapisu", "Błąd zapisu konfiguracji! Sprawdź miejsce w pamięci.",
                      "/config", "Powrót do konfiguracji", config.darkMode, 500);
        return;
    }

    if (previous.pinRelayBackup != config.pinRelayBackup)
    {
        digitalWrite(config.pinRelayBackup, config.relayActiveHigh ? LOW : HIGH);
        pinMode(config.pinRelayBackup, OUTPUT);
    }
    clearLedBrightnessPreview();

    // Konfiguracja zapisana - przekieruj z flagą sukcesu
    redirectTo(server, "/config?saved=1");
}

void handleWiFiPage()
{
    if (!checkAuth())
        return;

    Serial.println("[WEBSERVER] handleWiFiPage: Strona konfiguracji WiFi");

    server.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
    server.sendHeader("Pragma", "no-cache");
    server.sendHeader("Expires", "0");

    sendHtmlHeader(server, "Sieci WiFi - Strażnik Internetu", config.darkMode);

    String html;
    html.reserve(2048);

    html += F("</head><body><div class='container'>");
    html += F("<div style='text-align:center; margin-bottom:10px;'>");
    html += F("<h1 style='margin:0;'>📶 Konfiguracja sieci WiFi</h1>");
    html += F("</div>");

    html += F("<div class='section' style='margin-top:10px;'>");
    html += F("<label for='ssid'>Nazwa sieci (SSID):</label>");
    html += F("<input type='text' id='ssid' name='ssid' placeholder='Wprowadź SSID sieci WiFi'>");

    html += F("<label for='wifipass'>Hasło sieci:</label>");
    html += F("<div class='time-group'>");
    html += F("<input type='password' id='wifipass' name='pass' placeholder='Hasło WiFi'>");
    html += F("<button type='button' onclick=\"togglePassword('wifipass')\">👁️</button>");
    html += F("</div>");

    html += F("<label for='networkType'>Typ sieci:</label>");
    html += F("<select id='networkType' name='networkType'>");
    html += F("<option value='0'>🟢 Główna (Primary)</option>");
    html += F("<option value='1'>🔴 Rezerwowa (Backup)</option>");
    html += F("</select>");
    html += F("</div>");

    html += F("<div style='text-align:center; margin-top:20px; display:flex; flex-direction:column; gap:14px; align-items:center;'>");
    html += F("<div style='width:100%; max-width:300px;'>");
    html += F("<button type='button' id='saveWiFi' class='btn-blue btn-wide wifi-save-btn'>💾 Zapisz sieć WiFi</button>");
    html += F("</div>");

    html += F("<div class='section' style='width:100%;'>");
    html += F("<h3 style='text-align:center;'>Zapisane sieci WiFi</h3>");
    html += F("<p>Wyłączone sieci są pomijane przy łączeniu. Bieżące połączenie pozostaje aktywne do jego utraty.</p>");
    html += F("<div id='wifiList' style='display:flex; flex-direction:column; gap:8px;'></div>");
    html += F("</div>");

    html += F("<div style='display:flex; gap:10px; flex-wrap:wrap; justify-content:center;'>");
    html += F("<a href='/config'><button type='button'>⟵ Powrót do konfiguracji</button></a>");
    html += F("<a href='/'><button type='button'>Status</button></a>");
    html += F("</div>");
    html += F("</div>");

    html += F("</div>");

    server.sendContent(html);
    html = F(R"rawliteral(
<script>
function responseText(r){
    if(r.redirected) throw new Error('Sesja wygasła. Zaloguj się ponownie.');
    return r.text().then(text=>{
        if(!r.ok) throw new Error(text || 'Błąd żądania.');
        return text;
    });
}

function saveWiFi(){
    const ssid=document.getElementById('ssid').value.trim();
    const pass=document.getElementById('wifipass').value;
    const networkType=document.getElementById('networkType').value;
    if(!ssid){alert('Podaj nazwę sieci (SSID).'); return;}
    const body=`ssid=${encodeURIComponent(ssid)}&pass=${encodeURIComponent(pass)}&networkType=${networkType}`;
    fetch('/addwifi',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},credentials:'include',body})
    .then(responseText)
    .then(text=>{
        alert(text||'Sieć WiFi zapisana.');
        document.getElementById('wifipass').value='';
        loadWiFiList();
    })
    .catch(e=>{
        console.error(e);
        alert(e.message||'Błąd zapisu sieci WiFi.');
    });
}

function renderWiFiList(items){
    const wrap=document.getElementById('wifiList');
    if(!wrap) return;
    wrap.innerHTML='';
    if(!items || !items.length){
        wrap.innerHTML = "<p style='text-align:center; opacity:0.7;'>Brak zapisanych sieci</p>";
        return;
    }
    items.forEach(item=>{
        const div=document.createElement('div');
        const color=item.networkType==1? '#ff6b6b':'#28a745';
        const label=item.networkType==1? '🔴 Rezerwowa':'🟢 Główna';
        div.style.cssText='display:flex; justify-content:space-between; align-items:center; border-left:4px solid '+color+'; padding:8px; background:var(--inp); border:1px solid var(--brd); border-radius:6px; min-height:46px;';
        const info=document.createElement('span');
        const name=document.createElement('b');
        name.textContent=item.ssid;
        const state=document.createElement('small');
        state.style.opacity='0.7';
        state.textContent=` [${label}] - ${item.enabled ? 'Włączona' : 'Wyłączona'}`;
        info.append(name,state);
        div.appendChild(info);
        const actions=document.createElement('span');
        const toggle=document.createElement('button');
        toggle.type='button';
        toggle.textContent=item.enabled ? 'Wyłącz' : 'Włącz';
        toggle.onclick=()=>setWiFiEnabled(item.ssid,!item.enabled);
        actions.appendChild(toggle);
        const btn=document.createElement('button');
        btn.type='button';
        btn.textContent='🗑️ Usuń';
        btn.style.backgroundColor='#dc3545';
        btn.onclick=()=>removeWiFi(item.index,item.ssid);
        actions.appendChild(btn);
        div.appendChild(actions);
        wrap.appendChild(div);
    });
}

function loadWiFiList(){
    fetch('/listwifi',{method:'GET',credentials:'include'})
    .then(r=>{
        if(r.redirected) throw new Error('Sesja wygasła. Zaloguj się ponownie.');
        if(!r.ok) throw new Error('Błąd pobierania listy sieci.');
        return r.json();
    })
    .then(data=>renderWiFiList(data))
    .catch(e=>{
        console.error(e);
        const wrap=document.getElementById('wifiList');
        if(wrap) wrap.textContent=e.message || 'Błąd pobierania listy.';
    });
}

function setWiFiEnabled(ssid,enabled){
    const body=`ssid=${encodeURIComponent(ssid)}&enabled=${enabled ? '1' : '0'}`;
    fetch('/setwifienabled',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},credentials:'include',body})
    .then(responseText)
    .then(()=>loadWiFiList())
    .catch(e=>{
        console.error(e);
        alert(e.message||'Błąd zmiany stanu sieci WiFi.');
    });
}

function removeWiFi(idx,ssid){
    if(!confirm('Usunąć tę sieć?')) return;
    const body=`index=${idx}&ssid=${encodeURIComponent(ssid)}`;
    fetch('/removewifi',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},credentials:'include',body})
    .then(responseText)
    .then(text=>{
        alert(text||'Sieć usunięta.');
        loadWiFiList();
    })
    .catch(e=>{
        console.error(e);
        alert(e.message||'Błąd usuwania sieci.');
    });
}

document.addEventListener('DOMContentLoaded',()=>{
    const btn=document.getElementById('saveWiFi');
    if(btn){btn.addEventListener('click',saveWiFi);}
    loadWiFiList();
});
</script>
</body></html>
)rawliteral");

    server.sendContent(html);
    server.sendContent("");
    Serial.println("[WEBSERVER] handleWiFiPage: Zakończono wysyłanie");
}

void handleAddWiFi()
{
    if (!checkAuth())
        return;
    if (server.method() != HTTP_POST)
    {
        server.send(405, "text/plain", "Method Not Allowed");
        return;
    }

    String ssid = server.arg("ssid");
    ssid.trim();
    String pass = server.arg("pass");
    String type = server.arg("networkType");
    int networkType = type.toInt();

    Serial.printf("[WEBSERVER] handleAddWiFi: SSID='%s', Type=%d\n", ssid.c_str(), networkType);
    logEvent("WiFi: Proba dodania sieci: " + ssid);

    if (ssid.length() == 0 || ssid.length() > 32 || pass.length() > 64 ||
        ssid.indexOf('\n') >= 0 || ssid.indexOf('\r') >= 0 ||
        pass.indexOf('\n') >= 0 || pass.indexOf('\r') >= 0 ||
        (type != "0" && type != "1"))
    {
        server.send(400, "text/plain; charset=utf-8", "Sprawdź nazwę i hasło sieci oraz jej typ.");
        return;
    }

    if (!uaktualnijTablicePlik(ssid, pass, networkType))
    {
        logEvent("WiFi: Blad zapisu sieci");
        server.send(500, "text/plain; charset=utf-8", "Błąd zapisu sieci WiFi.");
        return;
    }

    String successMsg = "Sieć " + ssid + " (" + (networkType == 1 ? "rezerwowa" : "główna") + ") została zapisana.";
    server.send(200, "text/plain; charset=utf-8", successMsg);
}

void handleListWiFi()
{
    if (!checkAuth())
        return;

    server.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
    server.sendHeader("Pragma", "no-cache");
    server.sendHeader("Expires", "0");

    JsonDocument doc;
    JsonArray networks = doc.to<JsonArray>();
    for (int i = 0; i < wielkoscTablicy; i++)
    {
        if (tablica[i].ssid.length() == 0)
            continue;

        JsonObject network = networks.add<JsonObject>();
        network["index"] = i;
        network["ssid"] = tablica[i].ssid;
        network["networkType"] = tablica[i].networkType;
        network["enabled"] = tablica[i].enabled;
    }
    if (doc.overflowed())
    {
        server.send(500, "text/plain; charset=utf-8", "Brak pamięci na listę sieci.");
        return;
    }
    String json;
    if (serializeJson(doc, json) != measureJson(doc))
    {
        server.send(500, "text/plain; charset=utf-8", "Nie udało się przygotować listy sieci.");
        return;
    }
    server.send(200, "application/json", json);
}

void handleSetWiFiEnabled()
{
    if (!checkAuth())
        return;
    if (!server.hasArg("ssid") || !server.hasArg("enabled") ||
        (server.arg("enabled") != "0" && server.arg("enabled") != "1"))
    {
        server.send(400, "text/plain; charset=utf-8", "Nieprawidłowe dane sieci.");
        return;
    }

    String ssid = server.arg("ssid");
    for (int i = 0; i < wielkoscTablicy; i++)
    {
        if (ssid.length() == 0 || tablica[i].ssid != ssid)
            continue;

        bool previous = tablica[i].enabled;
        bool enabled = server.arg("enabled") == "1";
        if (previous != enabled)
        {
            tablica[i].enabled = enabled;
            if (!zapiszTabliceDoPliku(WIFI_CONFIG_FILES, tablica))
            {
                tablica[i].enabled = previous;
                logEvent("WiFi: Blad zapisu stanu sieci");
                server.send(500, "text/plain; charset=utf-8", "Błąd zapisu stanu sieci.");
                return;
            }
            if (!enabled && WiFi.status() != WL_CONNECTED && WiFi.SSID() == ssid &&
                !WiFi.disconnect(false, false))
                Serial.println("[WIFI] Nie udalo sie przerwac proby laczenia");
            logEvent(enabled ? "WiFi: Wlaczono zapisana siec" : "WiFi: Wylaczono zapisana siec");
        }
        server.send(200, "text/plain; charset=utf-8", enabled ? "Sieć włączona." : "Sieć wyłączona.");
        return;
    }
    server.send(404, "text/plain; charset=utf-8", "Nie znaleziono zapisanej sieci.");
}

void handleRemoveWiFi()
{
    if (!checkAuth())
        return;
    if (server.method() != HTTP_POST)
    {
        server.send(405, "text/plain", "Method Not Allowed");
        return;
    }

    int index = server.arg("index").toInt();
    if (server.hasArg("index") && server.arg("index") == String(index) &&
        index >= 0 && index < wielkoscTablicy && tablica[index].ssid.length() > 0 &&
        (!server.hasArg("ssid") || tablica[index].ssid == server.arg("ssid")))
    {
        WiFiNetwork previous[WIELKOSC_TABLICY];
        for (int i = 0; i < wielkoscTablicy; i++)
            previous[i] = tablica[i];
        for (int i = index; i < wielkoscTablicy - 1; i++)
            tablica[i] = tablica[i + 1];
        tablica[wielkoscTablicy - 1] = WiFiNetwork();
        if (!zapiszTabliceDoPliku(WIFI_CONFIG_FILES, tablica))
        {
            for (int i = 0; i < wielkoscTablicy; i++)
                tablica[i] = previous[i];
            logEvent("WiFi: Blad zapisu po usunieciu sieci");
            server.send(500, "text/plain; charset=utf-8", "Błąd zapisu po usunięciu sieci.");
            return;
        }
        server.send(200, "text/plain", "Sieć została usunięta z listy.");
    }
    else
    {
        server.send(400, "text/plain", "Nieprawidłowy indeks sieci.");
    }
}

void handleUpdatePage()
{
    if (!checkAuth())
    {
        return;
    }
    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server.send(200, "text/html; charset=utf-8", "");

    String html;
    html.reserve(1200);
    html = F("<!DOCTYPE html><html lang='pl'><head><meta charset='UTF-8'><meta name='viewport' content='width=device-width, initial-scale=1.0'><title>Aktualizacja OTA</title>");
    html += F("<link rel='icon' href='data:image/svg+xml;base64,PHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCI+PHBhdGggZmlsbD0iIzAwN2JmZiIgZD0iTTEyIDFMMyA1djZjMCA1LjU1IDMuODQgMTAuNzQgOSAxMiA1LjE2LTEuMjYgOS02LjQ1IDktMTJWNWwtOS00eiIvPjwvc3ZnPg=='>");
    html += F("<style>");
    server.sendContent(html);
    server.sendContent_P(HTML_THEME_STYLES);

    html = F(".container{max-width:640px;margin:auto;background:var(--card);padding:22px;border-radius:10px;box-shadow:0 10px 30px rgba(0,0,0,0.08);}h1{text-align:center;margin-bottom:10px;}p.subtitle{color:#666;margin-top:0;margin-bottom:16px;text-align:center;} .info{background:var(--inp);border:1px solid var(--brd);padding:10px;border-radius:6px;margin-bottom:12px;font-size:0.95em;}");
    html += F(".dropzone{margin-top:10px;border:2px dashed #007bff;border-radius:10px;padding:28px;text-align:center;background:rgba(0,123,255,0.05);color:var(--fg);transition:all 0.2s ease;} .dropzone.active{background:rgba(0,123,255,0.12);border-color:#0056b3;} .file-name{margin-top:10px;color:#666;font-size:0.9em;}");
    html += F(".btn-row{display:flex;gap:10px;flex-wrap:wrap;justify-content:center;margin-top:12px;}button{padding:10px 14px;background-color:var(--btn);color:white;border:none;border-radius:6px;cursor:pointer;}button:hover{background-color:var(--btn-hover);} .ghost{background:#6c757d;} .ghost:hover{background:#5a6268;}");
    html += F("#progress-wrap{width:100%;background-color:var(--inp);border:1px solid var(--brd);margin-top:20px;display:none;border-radius:6px;overflow:hidden;}#progress-bar{width:0%;height:18px;background-color:#28a745;text-align:center;line-height:18px;color:white;transition:width 0.2s ease;}");
    html += F(".muted{color:#777;font-size:0.9em;} .version{font-size:0.95em;color:#555;margin-bottom:8px;text-align:center;}");
    html += F("</style>");
    server.sendContent(html);

    server.sendContent(getThemeScript(config.darkMode));
    server.sendContent(F("</head><body>"));

    html = F("<div class='container'>");
    html += F("<h1>Aktualizacja OTA</h1>");
    html += F("<p class='version'>Aktualna wersja: <b>");
    html += APP_VERSION;
    html += F("</b></p>");
    html += F("<p class='subtitle'>Przeciągnij i upuść plik firmware (.bin) lub wybierz go ręcznie.</p>");
    html += F("<div class='info'>Podczas aktualizacji nie odłączaj zasilania. Po zakończeniu urządzenie zrestartuje się automatycznie.</div>");
    html += F("<div id='dropzone' class='dropzone' ondrop='handleDrop(event)' ondragover='handleDrag(event)' ondragleave='handleLeave(event)' onclick=\"document.getElementById('file').click();\">");
    html += F("<p style='margin:0 0 8px 0;'><b>📁 Przeciągnij i upuść</b> plik .bin tutaj</p>");
    html += F("<p class='muted' style='margin:0 0 8px 0; font-size:0.95em;'>lub <b style='color:#007bff; text-decoration:underline; cursor:pointer;'>kliknij tutaj</b>, aby wybrać plik</p>");
    html += F("<p id='fileName' class='file-name muted'>Nie wybrano pliku</p>");
    html += F("<input type='file' id='file' name='update' accept='.bin' style='display:none'>");
    html += F("</div>");
    html += F("<div class='btn-row'><button onclick='upload()'>Wgraj aktualizację</button><a href='/config'><button class='ghost'>Powrót</button></a></div>");
    html += F("<div id='progress-wrap'><div id='progress-bar'>0%</div></div>");
    html += F("</div>");

    html += F("<script>");
    html += F("let selectedFile = null;\n");
    html += F("const drop = document.getElementById('dropzone');\nconst fileInput = document.getElementById('file');\nconst fileNameEl = document.getElementById('fileName');\n");
    html += F("fileInput.addEventListener('change', ()=>{ if(fileInput.files.length){ setFile(fileInput.files[0]); } });\n");
    html += F("function setFile(f){ selectedFile = f; fileNameEl.textContent = 'Wybrano: ' + f.name; drop.classList.add('active'); }\n");
    html += F("function handleDrag(e){ e.preventDefault(); e.stopPropagation(); drop.classList.add('active'); }\n");
    html += F("function handleLeave(e){ e.preventDefault(); e.stopPropagation(); drop.classList.remove('active'); }\n");
    html += F("function handleDrop(e){ e.preventDefault(); e.stopPropagation(); drop.classList.add('active'); if(e.dataTransfer.files.length){ setFile(e.dataTransfer.files[0]); } }\n");
    html += F("function upload(){ if(!selectedFile){ alert('Wybierz plik .bin'); return; } if(!selectedFile.name.endsWith('.bin')){ alert('Błąd: Wymagany jest plik .bin'); return; } const formData = new FormData(); formData.append('update', selectedFile); const xhr = new XMLHttpRequest(); document.getElementById('progress-wrap').style.display='block'; xhr.upload.addEventListener('progress', function(e){ if(e.lengthComputable){ const percent = Math.round((e.loaded/e.total)*100); const bar = document.getElementById('progress-bar'); bar.style.width = percent + '%'; bar.innerText = percent + '%'; }}); xhr.onload = function(){ if(xhr.status === 200 && !xhr.responseURL.includes('/login')){ document.getElementById('progress-bar').innerText = 'Sukces! Restart...'; setTimeout(()=>{ window.location.href='/'; }, 15000); } else { alert(xhr.responseURL.includes('/login') ? 'Sesja wygasła. Zaloguj się ponownie.' : (xhr.responseText || 'Błąd aktualizacji!')); } }; xhr.onerror = function(){ alert('Błąd połączenia podczas aktualizacji.'); }; xhr.open('POST','/update'); xhr.send(formData); }\n");
    html += F("</script>");
    html += F("</body></html>");

    server.sendContent(html);
    server.sendContent(""); // zakończ transmisję
}

void handleUpdateResult()
{
    if (!checkAuth())
    {
        return;
    }
    if (routerResetInProgress)
    {
        server.send(409, "text/plain", "Reset routera jest juz w toku");
        return;
    }
    server.sendHeader("Connection", "close");
    if (!otaUploadSucceeded)
    {
        server.send(500, "text/plain; charset=utf-8", otaError.length() ? otaError : "Aktualizacja nie została zakończona.");
        logEvent("OTA: BLAD - aktualizacja zawiera bledy");
        return;
    }
    server.send(200, "text/html; charset=utf-8", "<META http-equiv='refresh' content='15;URL=/'><h1>Update Success!</h1><p>Rebooting...</p>");

    // Upewnij się, że system plików zapisał wszystkie dane przed restartem
    // (flush + unmount, kolejny start sam zamontuje FS)
    LittleFS.end();
    delay(100);

    ESP.restart();
}

void handleUpdateUpload()
{
    // Upload handler woła się wielokrotnie (chunkami), więc wyciszamy logi auth
    if (!checkAuth(true))
    {
        return;
    }
    if (routerResetInProgress)
        return;
    HTTPUpload &upload = server.upload();
    static size_t otaBytes = 0;    // zlicz zapisane bajty
    static String otaName;         // nazwa pliku do walidacji rozszerzenia
    if (upload.status == UPLOAD_FILE_START)
    {
        Serial.setDebugOutput(true);
        otaUploadSucceeded = false;
        otaStarted = false;
        otaError = "";
        otaBytes = 0;
        otaName = upload.filename;

        // Prosta walidacja: wymagane rozszerzenie .bin
        if (!otaName.endsWith(".bin"))
        {
            otaError = "Zły typ pliku (wymagany .bin).";
            Serial.println("[OTA] Invalid file extension, expected .bin");
            logEvent("OTA: BLAD - zly typ pliku (" + otaName + "), wymagany .bin");
            return;
        }

        Serial.printf("Update: %s\n", otaName.c_str());
        logEvent("OTA: Rozpoczeto aktualizacje firmware: " + otaName);

        uint32_t maxSketchSpace = (ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000;
        if (!Update.begin(maxSketchSpace))
        {
            Update.printError(Serial);
            logEvent("OTA: BLAD - nie mozna rozpoczac aktualizacji");
            otaError = "Nie można rozpocząć aktualizacji.";
        }
        else
            otaStarted = true;
    }
    else if (upload.status == UPLOAD_FILE_WRITE)
    {
        if (otaError.length())
        {
            return; // ignoruj dalsze chunki po błędzie
        }

        otaBytes += upload.currentSize;

        if (Update.write(upload.buf, upload.currentSize) != upload.currentSize)
        {
            Update.printError(Serial);
            otaError = "Błąd zapisu aktualizacji.";
        }
    }
    else if (upload.status == UPLOAD_FILE_END)
    {
        if (otaError.length())
        {
            Serial.println("[OTA] Upload aborted earlier");
            if (otaStarted)
                Update.end(false);
            Serial.setDebugOutput(false);
            return;
        }

        // Prosta walidacja rozmiaru > 0
        if (otaBytes == 0)
        {
            Serial.println("[OTA] Empty file uploaded");
            logEvent("OTA: BLAD - plik pusty (0 bajtow)");
            otaError = "Plik aktualizacji jest pusty.";
            Update.end(false); // Anuluj aktualizację (ESP8266 nie ma abort())
            Serial.setDebugOutput(false);
            return;
        }

        if (Update.end(true))
        {
            otaUploadSucceeded = true;
            Serial.printf("Update Success: %u\nRebooting...\n", upload.totalSize);
            logEvent("OTA: Aktualizacja zakonczona sukcesem (" + String(upload.totalSize) + " B). Restart...");
        }
        else
        {
            Update.printError(Serial);
            otaError = "Nie udało się zakończyć aktualizacji.";
            logEvent("OTA: BLAD - aktualizacja nie powiodla sie");
        }
        Serial.setDebugOutput(false);
    }
    else if (upload.status == UPLOAD_FILE_ABORTED)
    {
        if (otaStarted)
            Update.end(false);
        otaUploadSucceeded = false;
        otaError = "Przesyłanie aktualizacji przerwano.";
        Serial.setDebugOutput(false);
        logEvent("OTA: Przerwano przesylanie");
    }
    yield();
}

void handleManualConfig()
{
    if (!checkAuth())
        return;
    uruchomAP();
    uruchommDNS();
    statusMsg = "Tryb konfiguracyjny - ręczny";
    server.send(200, "text/html; charset=utf-8", "<h1>Tryb konfiguracyjny uruchomiony!</h1><p>Połącz się z siecią ESP8266_Config.</p><a href='/config'>Konfiguracja</a>");
}

void handleFactoryReset()
{
    if (!checkAuth())
        return;
    if (routerResetInProgress)
    {
        server.send(409, "text/plain", "Reset routera jest juz w toku");
        return;
    }

    // Usuwanie plików konfiguracyjnych
    if (LittleFS.exists(CONFIG_FILE))
        LittleFS.remove(CONFIG_FILE);
    if (LittleFS.exists(LOG_FILE))
        LittleFS.remove(LOG_FILE);
    if (LittleFS.exists(WIFI_CONFIG_FILES))
        LittleFS.remove(WIFI_CONFIG_FILES);
    if (LittleFS.exists("/wifi_config.txt"))
        LittleFS.remove("/wifi_config.txt");
    if (LittleFS.exists("/wifi_config.txt.bak"))
        LittleFS.remove("/wifi_config.txt.bak");

    sendCountdownPage(server, "🏭 Przywracanie ustawień fabrycznych",
                      "Konfiguracja została usunięta. Urządzenie uruchomi się w trybie AP. Połącz się z siecią ESP8266_Config.",
                      20, "/", config.darkMode);
    delay(500);
    ESP.restart();
}

void handleReboot()
{
    if (!checkAuth())
        return;
    if (routerResetInProgress)
    {
        server.send(409, "text/plain", "Reset routera jest juz w toku");
        return;
    }
    sendCountdownPage(server, "🔄 Restartowanie urządzenia",
                      "Urządzenie uruchamia się ponownie. Za chwilę nastąpi automatyczne przekierowanie...",
                      15, "/", config.darkMode);
    delay(500);
    ESP.restart();
}

void handleNotFound()
{
    server.send(404, "text/plain", "Not Found");
}

void handleSetBrightness()
{
    if (!checkAuth())
        return;

    int brightness;
    if (!readNumberField(server, "val", 0, 255, brightness))
    {
        server.send(400, "text/plain; charset=utf-8", "Jasność musi wynosić od 0 do 255.");
        return;
    }

    setLedBrightnessPreview(brightness);
    server.send(200, "text/plain", "OK");
}

void handleLedStatus()
{
    if (!checkAuth(true, false))
        return;
    server.sendHeader("Cache-Control", "no-store");
    String json = "{\"color\":\"";
    json += currentLedColor();
    json += "\"}";
    server.send(200, "application/json", json);
}

void handleSaveBrightness()
{
    if (!checkAuth())
        return;

    int previous = config.ledBrightness;
    config.ledBrightness = effectiveLedBrightness();
    if (saveConfig())
    {
        clearLedBrightnessPreview();
        server.send(200, "text/plain", "Saved");
    }
    else
    {
        config.ledBrightness = previous;
        server.send(500, "text/plain", "Error");
    }
}