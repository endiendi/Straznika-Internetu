# Strażnik Internetu (Internet Watchdog)

## Opis projektu
Urządzenie oparte na układzie ESP8266, którego zadaniem jest monitorowanie stabilności połączenia internetowego. W przypadku wykrycia awarii (brak odpowiedzi na Ping), urządzenie automatycznie resetuje router poprzez chwilowe odcięcie zasilania za pomocą przekaźnika.

## Funkcjonalności
*   **Monitorowanie**: Cykliczne sprawdzanie dostępności internetu (Ping do 8.8.8.8 i 1.1.1.1).
*   **Auto-Reset**: Automatyczny restart routera po przekroczeniu limitu błędów.
    Po przywróceniu zasilania strażnik sprawdza internet także podczas rozruchu routera;
    przed kolejnym automatycznym resetem stosuje przerwę. Panel działa, o ile połączenie
    z urządzeniem jest dostępne (np. przez osobną sieć lub AP).
*   **Panel WWW**: Konfiguracja parametrów, podgląd statusu i logów zdarzeń przez przeglądarkę.
*   **Sieć rezerwowa**: Opcjonalne przełączenie na drugi router/hotspot (domyślnie drugi przekaźnik D2).
*   **Długa awaria**: Kolejne automatyczne resety głównego routera są ponawiane bezterminowo, nie częściej niż co 30 minut od przywrócenia zasilania.

Po włączeniu zasilania, gdy zapisana sieć główna nie odpowiada, strażnik pozostaje w trybie
STA i ponawia połączenie co 30 sekund. Przez pierwsze 120 sekund po nieudanej początkowej
próbie nie uruchamia automatycznego resetu ani sieci rezerwowej. Po późniejszym połączeniu
stosuje ustawiony czas rozruchu routera przed naliczaniem błędów internetu. Jeśli połączenia
nadal brak, AP konfiguracyjne uruchamia się po 10 minutach; bez włączonej sieci głównej
AP jest dostępne od razu. Brak Wi-Fi po starcie nie dowodzi, że router uruchomił się równocześnie.
Po potwierdzonym powrocie internetu po awarii strażnik zapisuje jedno zdarzenie, także gdy
router nie wymagał resetu. Kolejne udane sprawdzenia nie generują takich wpisów.
Wpisy `STABILNOSC` podają czas od wykrycia przerwy do pierwszego udanego sprawdzenia
oraz co godzinę monitorowania czas bez wykrytych błędów. To wyniki okresowych pomiarów,
nie gwarancja ciągłej dostępności; liczniki czasu zerują się po restarcie ESP lub symulacji.
Dziennik ma limit 16 KiB zamiast 50 wpisów; po zapełnieniu zachowuje ostatnie około 8 KiB
pełnych wpisów. Panel pokazuje ostatnie 8 zdarzeń, a pobrany plik zawiera cały dziennik.
Diagnostyczny wpis `PING_DIAG` pojawia się przy pierwszym nieudanym sprawdzeniu i jego
powrocie; zawiera adres ESP, stan Wi-Fi i wpis ARP bramy przed i po pomiarze, tryb radia,
tryb uśpienia, wolną pamięć oraz wyniki i czasy pomiarów bramy oraz obu hostów.
Przy pierwszym błędzie `TCP_DIAG` dodatkowo sprawdza połączenie z portem 80 bramy
i portem 443 drugiego hosta (jeśli host jest adresem IP). Wynik negatywny jest
niejednoznaczny, ponieważ usługa może nie działać na danym porcie.
Strażnik wyłącza usypianie modemu Wi-Fi; może to zwiększyć pobór energii. Wpis startowy
potwierdza ustawienie lub informuje o błędzie.

Monitorowanie wysokiego pingu, zaplanowane resety i tryb uśpienia zostały usunięte. Stare pola tych funkcji w zapisanej konfiguracji są ignorowane.
Po restarcie ESP odstęp między resetami nie może być dokładnie odtworzony bez działającego zegara. Pięć kolejnych awarii ESP bez 20 minut stabilnej pracy uruchamia tryb bezpieczny: AP działa, ale automatyczne resety routera są wstrzymane do restartu ESP.

## Schemat połączeń (Wiring)

Urządzenie wykorzystuje następujące piny (domyślna konfiguracja dla ESP8266 / NodeMCU / Wemos D1 Mini):

| Element | Pin ESP | Opis |
| :--- | :--- | :--- |
| **Przekaźnik główny** | **D1** (GPIO 5) | Odcina zasilanie routera na czas resetu. Aktywny poziom zależy od `relayActiveHigh` i modułu przekaźnika. |
| **Przekaźnik backup** | **D2** (GPIO 4) | Opcjonalnie zasila router rezerwowy; pozostaje aktywny podczas korzystania z backupu i sprawdzania powrotu głównej sieci. |
| **Dioda Czerwona** | **D6** (GPIO 12) | Sygnalizuje błąd połączenia lub trwający reset. |
| **Dioda Zielona** | **D7** (GPIO 13) | Sygnalizuje poprawne połączenie z internetem. |
| **Dioda Niebieska** | **D8** (GPIO 15) | Sygnalizuje próby połączenia podczas uruchamiania. |
| **Przycisk** | **D5** (GPIO 14) | Przycisk sterujący (zwiera do masy/GND). Programowo włączony wewnętrzny rezystor pull-up, więc zewnętrzny nie jest wymagany. |

> **Uwaga:** Można zastosować diodę RGB (wspólna katoda/GND) podłączając odpowiednie piny R, G, B do wyjść D6, D7, D8. Pamiętaj o zastosowaniu rezystorów ograniczających prąd (np. 220Ω - 330Ω) na każdej linii sygnałowej diody.

## Sygnalizacja LED

*   🟢 **Zielona**: Internet działa poprawnie (z sieci głównej lub rezerwowej).
*   🔴 **Czerwona**: Wykryto błąd połączenia, trwa procedura resetu lub router jest wyłączony.
*   🔵 **Niebieska**: Sygnalizuje próby połączenia podczas uruchamiania.

## Obsługa przycisku

1.  **Krótkie naciśnięcie**: Resetuje główny router.
2.  **3–10 sekund**: Uruchamia punkt dostępowy konfiguracji.
3.  **Ponad 10 sekund**: Usuwa konfigurację i przywraca ustawienia fabryczne.

## Instalacja i Konfiguracja

### 1. Pierwsze uruchomienie
Po podłączeniu zasilania, jeśli urządzenie nie ma skonfigurowanej sieci WiFi, uruchomi własną sieć (Hotspot).
1.  Wyszukaj na telefonie/komputerze sieć WiFi o nazwie: **`ESP8266_Config`**.
2.  Połącz się z nią (brak hasła).
3.  Otwórz przeglądarkę i wpisz adres: **`http://192.168.4.1`** lub **`http://straznik.local`**.

### 2. Logowanie
Domyślne dane dostępowe do panelu:
*   Użytkownik: **`admin`**
*   Hasło: **`admin`**

### 3. Konfiguracja w panelu
W zakładce "Konfiguracja":
*   Ustawienia są podzielone na rozwijane sekcje. Zmiany we wszystkich sekcjach zapisuje wspólny przycisk.
*   **Sieci WiFi**: Wpisz nazwę (SSID) i hasło swojej sieci domowej, a następnie kliknij "Dodaj sieć".
    - Możesz oznaczyć sieć jako **Główna** (Primary) lub **Rezerwowa** (Backup) – rezerwowe włączają się gdy główna zawiedzie.
    - Na liście zapisanych sieci można wyłączyć lub ponownie włączyć sieć bez usuwania hasła. Wyłączona sieć jest pomijana przy następnym łączeniu; bieżące połączenie nie jest przerywane. Gdy nie ma włączonych sieci i Wi-Fi jest rozłączone, urządzenie uruchamia AP konfiguracyjne.
    - Starsze wersje firmware nie uwzględniają stanu włączenia i mogą próbować łączyć się z wyłączonymi sieciami.
*   **Parametry aplikacji**: Dostosuj czasy pingowania, limity błędów oraz czasy resetu routera.
*   **Wygląd**: Tryb ciemny zapisany w konfiguracji dotyczy całego panelu. Przełącznik na stronie statusu zmienia tylko jej bieżący wygląd.
*   **Diody LED**: Sekcja pokazuje aktualny kolor oraz legendę. Suwak pozwala sprawdzić jasność na żywo; ustawienie utrwala wspólny przycisk zapisu konfiguracji.
*   **Sieć Rezerwowa** (v1.1.2+): 
    - Włącz opcję "Sieć rezerwowa" jeśli posiadasz drugi router/hotspot.
    - Ustaw pin przekaźnika drugiego routera (domyślnie D2 / GPIO 4).
    - Skonfiguruj próg włączenia backupu (liczba błędów) i interwał powrotu do głównej.
Po zapisaniu konfiguracji urządzenie spróbuje połączyć się z Twoją siecią. Jeśli się uda, dioda zmieni kolor na zielony (po udanym pingu).

**Uwaga:** symulacje awarii w panelu mogą uruchomić rzeczywisty przekaźnik. Przed testami
odłącz od niego router i sprawdź działanie oraz polaryzację przekaźnika. Symulacja kończy
się po jednym resecie routera albo po ręcznym zatrzymaniu; następnie urządzenie sprawdza
rzeczywiste połączenie. Symulacja braku Wi-Fi nie rozłącza działającego Wi-Fi.

### 4. Sieć Rezerwowa (Backup Network) – v1.1.2+

Jeśli posiadasz drugi router lub hotspot:

1. **Przygotowanie sprzętu:**
    - Podłącz drugi router do drugiego przekaźnika (domyślnie pin D2 lub inny bezpieczny).
   - Upewnij się, że drugi router ma własną sieć WiFi skonfigurowaną.

2. **Dodanie sieci rezerwowej:**
   - W panelu przejdź do "Sieci WiFi".
   - Dodaj sieć drugiego routera i **zaznacz ją jako "Rezerwowa"**.

3. **Włączenie funkcji:**
   - Przejdź do sekcji "Sieć Rezerwowa".
   - Włącz opcję "Sieć rezerwowa".
   - Ustaw parametry (próg włączenia, interwał powrotu).

**Jak to działa:**
- Po skonfigurowanej liczbie nieudanych kontroli sieci głównej strażnik włącza drugi przekaźnik i próbuje połączyć się z siecią rezerwową.
- Okresowo próbuje sieci głównej, pozostawiając zasilanie rezerwowego routera włączone. Wyłączy je dopiero po potwierdzeniu internetu w sieci głównej.
- Gdy próba powrotu się nie powiedzie, wraca do sieci rezerwowej i w razie potrzeby ponawia reset głównego routera, z zachowaniem 30-minutowej przerwy.
- Punkt AP może działać równocześnie z próbami połączenia. Bez zapisanej, włączonej sieci strażnik pozostaje w AP i nie resetuje routera.

> **Przed podłączeniem routerów:** sprawdź moduły i polaryzację obu przekaźników przy odłączonych routerach. Stan wyjść podczas startu ESP zależy również od sprzętu; sam program nie gwarantuje bezpiecznego poziomu przed uruchomieniem firmware.

## Aktualizacja oprogramowania (OTA)

Urządzenie wspiera aktualizację bezprzewodową.
1.  W panelu WWW przejdź do sekcji "Inne opcje".
2.  Kliknij przycisk **Aktualizacja (OTA)**.
3.  Wybierz plik `.bin` z nowym firmwarem i kliknij "Wgraj".

## Historia wersji

- **v1.1.2** (2026-01-04) – Sieć rezerwowa (Backup Network): automatyczne przełączenie na drugi router przy wyczerpaniu procedur naprawy głównej. Filtrowanie sieci, blokada AP w backup, grace period dla backup routera.
- **v1.0.48** – Wersja bazowa z monitorowaniem, auto-resetem i panelem konfiguracyjnym.

---

*Projekt stworzony w środowisku PlatformIO.*