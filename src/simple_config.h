#ifndef SIMPLE_CONFIG_H
#define SIMPLE_CONFIG_H

static bool readTimeField(ESP8266WebServer &srv, const char *name, unsigned long &value)
{
    String raw = srv.arg(name);
    if (raw.length() == 0 || raw.length() > 8)
        return false;
    for (unsigned int i = 0; i < raw.length(); i++)
        if (raw[i] < '0' || raw[i] > '9')
            return false;
    unsigned long parsed = strtoul(raw.c_str(), nullptr, 10);
    if (parsed < 1000UL || parsed > 86400000UL)
        return false;
    value = parsed;
    return true;
}

static bool readNumberField(ESP8266WebServer &srv, const char *name, int min, int max, int &value)
{
    String raw = srv.arg(name);
    if (raw.length() == 0 || raw.length() > 3)
        return false;
    for (unsigned int i = 0; i < raw.length(); i++)
        if (raw[i] < '0' || raw[i] > '9')
            return false;
    int parsed = raw.toInt();
    if (parsed < min || parsed > max)
        return false;
    value = parsed;
    return true;
}

static bool parseSimpleConfig(ESP8266WebServer &srv, Config &cfg)
{
    if (!readTimeField(srv, "pingInterval", cfg.pingInterval) ||
        !readTimeField(srv, "routerOffTime", cfg.routerOffTime) ||
        !readTimeField(srv, "baseBootTime", cfg.baseBootTime) ||
        !readTimeField(srv, "noWiFiInitialTimeout", cfg.noWiFiInitialTimeout) ||
        !readTimeField(srv, "backupNetworkRetryInterval", cfg.backupNetworkRetryInterval))
    {
        sendErrorPage(srv, "Błąd walidacji", "Czasy muszą wynosić od 1 sekundy do 24 godzin.",
                      "/config", "Powrót", cfg.darkMode);
        return false;
    }

    int backupPin;
    if (!readNumberField(srv, "failLimit", 1, 100, cfg.failLimit) ||
        !readNumberField(srv, "backupNetworkFailLimit", 1, 100, cfg.backupNetworkFailLimit) ||
        !readNumberField(srv, "ledBrightness", 0, 255, cfg.ledBrightness) ||
        !readNumberField(srv, "pinRelayBackup", 0, 16, backupPin))
    {
        sendErrorPage(srv, "Błąd walidacji", "Sprawdź limity błędów, jasność diod i numer GPIO.",
                      "/config", "Powrót", cfg.darkMode);
        return false;
    }
    cfg.host1 = srv.arg("host1");
    cfg.host2 = srv.arg("host2");
    cfg.manualGatewayIP = srv.arg("manualGatewayIP");
    cfg.manualGatewayIP.trim();
    cfg.adminUser = srv.arg("adminUser");
    cfg.adminPass = srv.arg("adminPass");
    cfg.watchdogEnabled = srv.hasArg("watchdogEnabled");
    cfg.enableBackupNetwork = srv.hasArg("enableBackupNetwork");
    cfg.darkMode = srv.hasArg("darkMode");
    if ((backupPin >= 6 && backupPin <= 11) ||
        backupPin == cfg.pinRelay || backupPin == cfg.pinRed || backupPin == cfg.pinGreen ||
        backupPin == cfg.pinBlue || backupPin == cfg.pinButton ||
        (config.backupNetworkActive && backupPin != config.pinRelayBackup))
    {
        sendErrorPage(srv, "Błąd walidacji", "GPIO jest zajęte, niedozwolone lub sieć rezerwowa jest aktywna.",
                      "/config", "Powrót", cfg.darkMode);
        return false;
    }
    if (!isValidIP(cfg.host1) || !isValidIP(cfg.host2) || cfg.host1 == cfg.host2 ||
        !isValidGatewayIP(cfg.manualGatewayIP) ||
        cfg.adminUser.length() == 0 || cfg.adminPass.length() == 0)
    {
        sendErrorPage(srv, "Błąd walidacji", "Sprawdź limity, różne adresy IPv4 i dane administratora.",
                      "/config", "Powrót", cfg.darkMode);
        return false;
    }
    cfg.pinRelayBackup = backupPin;
    return true;
}

static void showSimpleConfig()
{
    if (!checkAuth())
        return;
    sendHtmlHeader(server, "Konfiguracja - Strażnik Internetu", config.darkMode);
    String html = F("</head><body onload='initTheme()'><div class='container'><h1>Konfiguracja</h1>"
                    "<form id='configForm' action='/saveconfig' method='POST'>"
                    "<details class='config-group'><summary>Monitorowanie</summary><div class='config-group-content'>");
    html += generateCheckbox("watchdogEnabled", config.watchdogEnabled, "Włącz automatyczne monitorowanie");
    html += generateTimeInput("pingInterval", config.pingInterval, "Odstęp między sprawdzeniami");
    html += F("<label for='failLimitSensitivity'>Czułość strażnika:</label>"
              "<div class='brightness-control'><input type='range' id='failLimitSensitivity' min='1' max='100' value='");
    html += config.failLimit;
    html += F("'><output id='failLimitSensitivityVal' for='failLimitSensitivity'>");
    html += config.failLimit;
    html += F("</output></div><p>Mniejsza liczba błędów oznacza szybszą reakcję. Możesz użyć suwaka "
              "lub wpisać dokładną wartość poniżej.</p>");
    html += generateNumberInput("failLimit", config.failLimit, "Liczba błędów przed resetem", 1, true, 100);
    html += generateIpInput("host1", config.host1, "Adres testowy 1");
    html += generateIpInput("host2", config.host2, "Adres testowy 2");
    html += generateIpInput("manualGatewayIP", config.manualGatewayIP, "Adres bramy do testu (opcjonalny)", false);
    html += F("<p>Automatycznie wykryta brama bieżącej sieci: <strong>");
    if (WiFi.status() == WL_CONNECTED && WiFi.gatewayIP() != IPAddress(0, 0, 0, 0))
        html += WiFi.gatewayIP().toString();
    else
        html += F("niedostępna");
    html += F("</strong>. Puste pole oznacza automatyczny wybór. Wpisany adres jest używany "
              "tylko do testu ping, również w sieci rezerwowej; nie zmienia ustawień sieci. "
              "O dostępności internetu decydują adresy testowe 1 i 2.</p>");
    html += generateTimeInput("noWiFiInitialTimeout", config.noWiFiInitialTimeout, "Czas braku WiFi przed resetem");
    html += generateTimeInput("routerOffTime", config.routerOffTime, "Czas odłączenia routera");
    html += generateTimeInput("baseBootTime", config.baseBootTime, "Czas rozruchu routera");
    html += F("<p>Po nieudanym resecie kolejna próba nastąpi najwcześniej po 30 minutach.</p></div></details>");
    server.sendContent(html);

    html = F("<details class='config-group'><summary>Sieć rezerwowa</summary><div class='config-group-content'>");
    html += generateCheckbox("enableBackupNetwork", config.enableBackupNetwork, "Włącz sieć rezerwową");
    html += generateNumberInput("backupNetworkFailLimit", config.backupNetworkFailLimit,
                                "Liczba błędów przed przełączeniem", 1, true, 100);
    html += generateTimeInput("backupNetworkRetryInterval", config.backupNetworkRetryInterval,
                              "Odstęp prób powrotu do sieci głównej");
    html += generateNumberInput("pinRelayBackup", config.pinRelayBackup, "Pin przekaźnika rezerwowego (GPIO)", 0, true, 16);
    html += F("<p>Drugi przekaźnik pozostaje włączony podczas pracy na sieci rezerwowej.</p>"
              "</div></details>");
    server.sendContent(html);

    String color = currentLedColor();
    const char *colorLabel = color == "green" ? "Zielona" : color == "red" ? "Czerwona"
                                                        : color == "blue"  ? "Niebieska"
                                                        : color == "mixed" ? "Mieszana"
                                                                           : "Wyłączona";
    html = F("<details class='config-group' id='ledSection'><summary>Diody LED</summary>"
             "<div class='config-group-content'><p>Bieżący kolor: <strong id='ledCurrent' aria-live='polite'>");
    html += colorLabel;
    html += F("</strong></p><div class='legend-row'><span id='led-green' class='dot dot-green");
    if (color == "green")
        html += F(" glow-green");
    html += F("'></span><b>Zielona:</b> internet potwierdzony</div>"
              "<div class='legend-row'><span id='led-red' class='dot dot-red");
    if (color == "red")
        html += F(" glow-red");
    html += F("'></span><b>Czerwona:</b> brak połączenia, reset lub tryb bezpieczny</div>"
              "<div class='legend-row'><span id='led-blue' class='dot dot-blue");
    if (color == "blue")
        html += F(" glow-blue");
    html += F("'></span><b>Niebieska:</b> próba połączenia podczas uruchamiania</div>"
              "<label for='ledBrightness'>Jasność diod LED:</label><div class='brightness-control'>"
              "<input type='range' id='ledBrightness' name='ledBrightness' min='0' max='255' value='");
    html += config.ledBrightness;
    html += F("'><output id='ledBrightnessVal' for='ledBrightness'>");
    html += config.ledBrightness;
    html += F("</output></div><p>0 = wyłączone, 255 = pełna jasność. Podgląd działa od razu "
              "i pozostaje aktywny do zapisu lub restartu. Ustawienie utrwala przycisk „Zapisz konfigurację”.</p>"
              "<p id='ledError' role='status'></p></div></details>"
              "<details class='config-group'><summary>Panel</summary><div class='config-group-content'>");
    html += generateCheckbox("darkMode", config.darkMode, "Tryb ciemny");
    html += generateTextInput("adminUser", config.adminUser, "Login administratora", "", true);
    html += generatePasswordInput("adminPass", config.adminPass, "Hasło administratora");
    html += F("</div></details><button type='submit'>Zapisz konfigurację</button></form>"
              "<div class='btn-row'><a href='/wifi'><button type='button'>Zapisane sieci WiFi</button></a>"
              "<a href='/'><button type='button'>Status</button></a></div>");
    server.sendContent(html);

    html = "";
    if (simStatus.length())
        html += "<p class='status-msg'>" + escapeHtml(simStatus) + "</p>";
    html += F("<details class='config-group'><summary>Diagnostyka i testy</summary><div class='config-group-content'>"
              "<p>Symulacje uruchamiają rzeczywisty przekaźnik. Odłącz oba routery przed testem. "
              "Wymagają włączonego monitorowania i podlegają przerwie między resetami.</p>"
              "<div class='btn-row'>"
              "<a href='/test/pingfail'><button type='button'>Symuluj brak internetu</button></a>"
              "<a href='/test/nowifi'><button type='button'>Symuluj brak WiFi</button></a>"
              "<a href='/test/stop'><button type='button'>Zatrzymaj symulację</button></a>"
              "</div><div class='btn-row'>"
              "<a href='/reset' onclick=\"return confirm('Zresetować router?')\"><button type='button'>Reset routera</button></a>"
              "<a href='/manualconfig'><button type='button'>Tryb konfiguracji AP</button></a>"
              "<a href='/reboot'><button type='button'>Restart ESP</button></a>"
              "<a href='/downloadlogs'><button type='button'>Pobierz logi</button></a>"
              "<a href='/clearresetcounters'><button type='button'>Wyczyść liczniki</button></a>"
              "<a href='/update'><button type='button'>Aktualizacja OTA</button></a>"
              "<a href='/factoryreset' onclick=\"return confirm('Usunąć konfigurację?')\"><button type='button'>Ustawienia fabryczne</button></a>"
              "<a href='/logout'><button type='button'>Wyloguj</button></a>"
              "</div></div></details></div>"
              "<script>document.addEventListener('DOMContentLoaded',function(){");
    const char *fields[] = {"pingInterval", "routerOffTime", "baseBootTime",
                            "noWiFiInitialTimeout", "backupNetworkRetryInterval"};
    for (const char *field : fields)
    {
        html += F("initTimeField('");
        html += field;
        html += F("',document.getElementById('");
        html += field;
        html += F("').value);");
    }
    html += F(R"rawliteral(
const form=document.getElementById('configForm');
const failLimit=document.getElementById('failLimit');
const failLimitSlider=document.getElementById('failLimitSensitivity');
const failLimitValue=document.getElementById('failLimitSensitivityVal');
function syncFailLimit(value){
    const parsed=Number(value);
    if(Number.isInteger(parsed) && parsed>=1 && parsed<=100){
        failLimitSlider.value=parsed;
        failLimitValue.textContent=parsed;
    }
}
failLimitSlider.addEventListener('input',function(){
    failLimit.value=failLimitSlider.value;
    failLimitValue.textContent=failLimitSlider.value;
});
failLimit.addEventListener('input',function(){syncFailLimit(failLimit.value);});
form.addEventListener('invalid',function(e){
    const group=e.target.closest('details');
    if(group) group.open=true;
},true);
const slider=document.getElementById('ledBrightness');
const error=document.getElementById('ledError');
const section=document.getElementById('ledSection');
const labels={green:'Zielona',red:'Czerwona',blue:'Niebieska',off:'Wyłączona',mixed:'Mieszana'};
let previewTimer;
let previewRequest=Promise.resolve();
let statusTimer;
function showLedColor(color){
    document.getElementById('ledCurrent').textContent=labels[color] || 'Nieznany';
    ['green','red','blue'].forEach(name=>
        document.getElementById('led-'+name).classList.toggle('glow-'+name,color===name));
}
async function updateLedStatus(){
    if(!section.open) return;
    try {
        const response=await fetch('/ledstatus',{cache:'no-store'});
        if(response.redirected) throw new Error('Sesja wygasła. Zaloguj się ponownie.');
        if(!response.ok) throw new Error('Nie udało się odczytać stanu diody.');
        showLedColor((await response.json()).color);
    } catch(e) {
        document.getElementById('ledCurrent').textContent=e.message;
    }
}
section.addEventListener('toggle',function(){
    clearInterval(statusTimer);
    if(section.open){
        updateLedStatus();
        statusTimer=setInterval(updateLedStatus,5000);
    }
});
slider.addEventListener('input',function(){
    document.getElementById('ledBrightnessVal').textContent=slider.value;
    clearTimeout(previewTimer);
    const value=slider.value;
    previewTimer=setTimeout(function(){
        previewTimer=null;
        previewRequest=previewRequest.then(async function(){
            const response=await fetch('/setbrightness?val='+encodeURIComponent(value));
            if(response.redirected) throw new Error('Sesja wygasła. Zaloguj się ponownie.');
            if(!response.ok) throw new Error('Nie udało się ustawić podglądu jasności.');
            error.textContent='';
            await updateLedStatus();
        }).catch(function(e){error.textContent=e.message;});
    },120);
});
form.addEventListener('submit',function(e){
    e.preventDefault();
    clearTimeout(previewTimer);
    previewRequest.then(function(){form.submit();});
});
showSaveNotice();});</script></body></html>
)rawliteral");
    server.sendContent(html);
    server.sendContent("");
}

#endif
