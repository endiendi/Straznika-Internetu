#include <Arduino.h>
#include <unity.h>
#include "config.h"
#include "recovery_timing.h"
#include "WiFiConfig.h"
#include "html_common.h"
#include "led_state.h"
#include "event_log.h"

void test_isValidIP_accept_valid()
{
    const char *valid[] = {
        "0.0.0.0",
        "8.8.8.8",
        "192.168.4.1",
        "255.255.255.255"};

    for (auto ip : valid)
    {
        TEST_ASSERT_TRUE_MESSAGE(isValidIP(String(ip)), ip);
    }
}

void test_isValidIP_reject_invalid()
{
    const char *invalid[] = {
        "",          // pusty
        "1.1.1",     // za mało oktetów
        "1.1.1.1.1", // za dużo oktetów
        "300.1.1.1", // oktet > 255
        "256..1",    // brakujące oktety
        "1..1.1",
        ".1.1.1",
        "1.1.1.",
        "abc.def"}; // nie-numeryczne

    for (auto ip : invalid)
    {
        TEST_ASSERT_FALSE_MESSAGE(isValidIP(String(ip)), ip);
    }
}

void test_gateway_validation_and_selection()
{
    const IPAddress detected(192, 168, 1, 1);
    TEST_ASSERT_EQUAL_STRING("", Config().manualGatewayIP.c_str());
    TEST_ASSERT_TRUE(isValidGatewayIP(""));
    TEST_ASSERT_TRUE(isValidGatewayIP("192.168.10.1"));
    TEST_ASSERT_FALSE(isValidGatewayIP("0.0.0.0"));
    TEST_ASSERT_FALSE(isValidGatewayIP("300.1.1.1"));
    TEST_ASSERT_FALSE(isValidGatewayIP("not-an-ip"));
    TEST_ASSERT_TRUE(selectGatewayIP("", detected) == detected);
    TEST_ASSERT_TRUE(selectGatewayIP("192.168.10.1", detected) == IPAddress(192, 168, 10, 1));
    TEST_ASSERT_TRUE(selectGatewayIP("not-an-ip", detected) == IPAddress(0, 0, 0, 0));
}

void test_escape_html_preserves_special_characters_as_text()
{
    TEST_ASSERT_EQUAL_STRING("O&#39;Brien &amp; &lt;router&gt; &quot;WiFi&quot;",
                             escapeHtml("O'Brien & <router> \"WiFi\"").c_str());
}

void test_led_color_reflects_output_and_brightness()
{
    TEST_ASSERT_EQUAL_STRING("green", ledColorForState(false, true, false, 128));
    TEST_ASSERT_EQUAL_STRING("red", ledColorForState(true, false, false, 128));
    TEST_ASSERT_EQUAL_STRING("blue", ledColorForState(false, false, true, 128));
    TEST_ASSERT_EQUAL_STRING("off", ledColorForState(true, false, false, 0));
    TEST_ASSERT_EQUAL_STRING("off", ledColorForState(false, false, false, 128));
    TEST_ASSERT_EQUAL_STRING("mixed", ledColorForState(true, true, false, 128));
}

void test_failure_requires_consecutive_errors_or_wifi_timeout()
{
    TEST_ASSERT_FALSE(failureRequiresReset(true, false, 60000, 0, 60000, 2, 3));
    TEST_ASSERT_TRUE(failureRequiresReset(true, false, 60000, 0, 60000, 3, 3));
    TEST_ASSERT_FALSE(failureRequiresReset(false, false, 60000, 0, 60000, 3, 3));
    TEST_ASSERT_FALSE(failureRequiresReset(false, true, 60999, 1000, 60000, 0, 3));
    TEST_ASSERT_TRUE(failureRequiresReset(false, true, 61000, 1000, 60000, 0, 3));
    TEST_ASSERT_TRUE(failureRequiresReset(false, true, 0x00000010UL, 0xfffffff0UL, 32, 0, 3));
}

void test_config_default_pins()
{
    TEST_ASSERT_EQUAL(D1, config.pinRelay);
    TEST_ASSERT_EQUAL(D2, config.pinRelayBackup);
    TEST_ASSERT_EQUAL(D5, config.pinButton);
    TEST_ASSERT_FALSE(config.relayActiveHigh);
}

void test_config_default_timing()
{
    TEST_ASSERT_EQUAL_UINT32(60000UL, config.pingInterval);
    TEST_ASSERT_EQUAL_UINT32(60000UL, config.routerOffTime);
    TEST_ASSERT_EQUAL_UINT32(150000UL, config.baseBootTime);
    TEST_ASSERT_EQUAL(6, config.failLimit);
    TEST_ASSERT_EQUAL_UINT32(300000UL, config.noWiFiInitialTimeout);
}

void test_ap_activation_waits_for_extended_wifi_loss()
{
    TEST_ASSERT_FALSE(apActivationDue(false, 600000, 0, 600000));
    TEST_ASSERT_FALSE(apActivationDue(true, 599999, 100, 600000));
    TEST_ASSERT_TRUE(apActivationDue(true, 600100, 100, 600000));
}

void test_startup_wifi_recovery_waits_then_grants_one_delayed_connection()
{
    StartupWifiRecovery recovery;
    TEST_ASSERT_FALSE(recovery.waiting(100));
    TEST_ASSERT_FALSE(recovery.connected());
    recovery.start(100);
    TEST_ASSERT_TRUE(recovery.waiting(120099));
    TEST_ASSERT_FALSE(recovery.waiting(120100));
    TEST_ASSERT_TRUE(recovery.connected());
    TEST_ASSERT_FALSE(recovery.connected());
    TEST_ASSERT_FALSE(recovery.waiting(120101));
}

void test_startup_wifi_recovery_cancel_and_millis_wrap()
{
    StartupWifiRecovery recovery;
    recovery.start(0xfffffff0UL);
    TEST_ASSERT_TRUE(recovery.waiting(0x00000010UL));
    TEST_ASSERT_FALSE(recovery.waiting(0x0001d4b0UL));
    recovery.cancel();
    TEST_ASSERT_FALSE(recovery.connected());
    recovery.start(0);
    TEST_ASSERT_TRUE(recovery.connected());
    TEST_ASSERT_FALSE(recovery.waiting(1));
}

void test_internet_stability_tracks_recovery_and_periodic_success()
{
    InternetStability stability;
    uint32_t duration = 0;
    bool recovered = false;
    TEST_ASSERT_FALSE(stability.success(100, duration, recovered));
    TEST_ASSERT_FALSE(stability.success(3600099, duration, recovered));
    TEST_ASSERT_TRUE(stability.success(3600100, duration, recovered));
    TEST_ASSERT_FALSE(recovered);
    TEST_ASSERT_EQUAL_UINT32(3600000, duration);
    TEST_ASSERT_TRUE(stability.failure(3605100, duration));
    TEST_ASSERT_EQUAL_UINT32(5000, duration);
    TEST_ASSERT_FALSE(stability.failure(3606100, duration));
    TEST_ASSERT_TRUE(stability.success(3610100, duration, recovered));
    TEST_ASSERT_TRUE(recovered);
    TEST_ASSERT_EQUAL_UINT32(5000, duration);
    TEST_ASSERT_FALSE(stability.success(3610101, duration, recovered));
    stability.reset();
    TEST_ASSERT_FALSE(stability.success(4000000, duration, recovered));
}

void test_internet_stability_handles_millis_wrap()
{
    InternetStability stability;
    uint32_t duration;
    bool recovered;
    TEST_ASSERT_TRUE(stability.failure(0xfffffff0UL, duration));
    TEST_ASSERT_TRUE(stability.success(0x00000010UL, duration, recovered));
    TEST_ASSERT_TRUE(recovered);
    TEST_ASSERT_EQUAL_UINT32(32, duration);
}

void test_event_log_keeps_more_than_50_entries_and_rotates_complete_lines()
{
    const char *path = "/test_events.log";
    const char *temp = "/test_events.tmp";
    TEST_ASSERT_TRUE(LittleFS.begin());
    TEST_ASSERT_FALSE(LittleFS.exists(path));
    TEST_ASSERT_FALSE(LittleFS.exists(temp));
    File stale = LittleFS.open(temp, "w");
    TEST_ASSERT_TRUE((bool)stale);
    stale.print("incomplete rotation");
    stale.close();
    for (int i = 0; i < 200; i++)
    {
        String line = String(i) + ":";
        while (line.length() < 99)
            line += 'x';
        line += '\n';
        TEST_ASSERT_TRUE(appendEventLog(path, temp, line));
    }
    File file = LittleFS.open(path, "r");
    TEST_ASSERT_TRUE((bool)file);
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(EVENT_LOG_MAX_BYTES, file.size());
    int count = 0;
    int previous = -1;
    while (file.available())
    {
        String line = file.readStringUntil('\n');
        int colon = line.indexOf(':');
        TEST_ASSERT_GREATER_THAN(0, colon);
        TEST_ASSERT_EQUAL_UINT32(99, line.length());
        int number = line.substring(0, colon).toInt();
        if (previous >= 0)
            TEST_ASSERT_EQUAL(previous + 1, number);
        previous = number;
        count++;
    }
    file.close();
    TEST_ASSERT_GREATER_THAN(50, count);
    TEST_ASSERT_EQUAL(199, previous);
    TEST_ASSERT_TRUE(LittleFS.remove(path));
    TEST_ASSERT_FALSE(LittleFS.exists(temp));
}

void test_router_reset_timing()
{
    TEST_ASSERT_FALSE(routerOffTimeElapsed(1099, 1000, 100));
    TEST_ASSERT_TRUE(routerOffTimeElapsed(1100, 1000, 100));
    TEST_ASSERT_FALSE(routerOffTimeElapsed(0x00000010UL, 0xfffffff0UL, 33));
    TEST_ASSERT_TRUE(routerOffTimeElapsed(0x00000011UL, 0xfffffff0UL, 33));
}

void test_reset_cooldown()
{
    TEST_ASSERT_EQUAL_UINT32(0, resetCooldownRemaining(1000, 900, 300000, 0));
    TEST_ASSERT_EQUAL_UINT32(299900, resetCooldownRemaining(1000, 900, 300000, 1));
    TEST_ASSERT_EQUAL_UINT32(0, resetCooldownRemaining(300900, 900, 300000, 1));
    TEST_ASSERT_EQUAL_UINT32(1, resetCooldownRemaining(0x00000010UL, 0xfffffff0UL, 33, 1));
    TEST_ASSERT_EQUAL_UINT32(0, resetCooldownRemaining(0x00000011UL, 0xfffffff0UL, 33, 1));
}

void test_wifi_reconnect_requires_real_disconnect_and_interval()
{
    TEST_ASSERT_FALSE(wifiReconnectDue(true, 40000, 0, 30000));
    TEST_ASSERT_FALSE(wifiReconnectDue(false, 29999, 0, 30000));
    TEST_ASSERT_TRUE(wifiReconnectDue(false, 30000, 0, 30000));
    TEST_ASSERT_TRUE(wifiReconnectDue(false, 0x00000010UL, 0xfffffff0UL, 32));
}

void test_enabled_wifi_selection_skips_disabled_and_other_types()
{
    WiFiNetwork networks[4];
    networks[0].ssid = "disabled-primary";
    networks[0].networkType = 0;
    networks[0].enabled = false;
    networks[1].ssid = "backup";
    networks[1].networkType = 1;
    networks[2].ssid = "enabled-primary";
    networks[2].networkType = 0;
    networks[3].ssid = "";
    TEST_ASSERT_EQUAL(2, liczbaWlaczonychSieci(networks, 4));
    TEST_ASSERT_EQUAL(2, znajdzWlaczonaSiec(networks, 4, 0));
    TEST_ASSERT_EQUAL(1, znajdzWlaczonaSiec(networks, 4, 1, 2));
    networks[2].enabled = false;
    TEST_ASSERT_EQUAL(-1, znajdzWlaczonaSiec(networks, 4, 0));
    TEST_ASSERT_EQUAL(1, znajdzWlaczonaSiec(networks, 4, -1));
}

void test_wifi_enabled_persistence_and_legacy_format()
{
    const char *path = "/test_wifi_enabled.txt";
    TEST_ASSERT_TRUE(LittleFS.begin());
    TEST_ASSERT_FALSE(LittleFS.exists(path));
    WiFiNetwork saved[WIELKOSC_TABLICY];
    for (int i = 0; i < wielkoscTablicy; i++)
        saved[i] = tablica[i];

    File file = LittleFS.open(path, "w");
    TEST_ASSERT_TRUE((bool)file);
    file.print("old-primary\nold-password\n0\nold-backup\nbackup-password\n1\n");
    file.close();
    odczytajTabliceZPliku(path);
    bool legacyEnabled = tablica[0].enabled && tablica[1].enabled;
    tablica[0].enabled = false;
    bool written = zapiszTabliceDoPliku(path, tablica);
    wyczyscTablice(tablica, wielkoscTablicy);
    odczytajTabliceZPliku(path);
    bool restored = tablica[0].ssid == "old-primary" && tablica[0].pass == "old-password" &&
                    tablica[0].networkType == 0 && !tablica[0].enabled &&
                    tablica[1].ssid == "old-backup" && tablica[1].networkType == 1 && tablica[1].enabled;
    LittleFS.remove(path);
    for (int i = 0; i < wielkoscTablicy; i++)
        tablica[i] = saved[i];
    TEST_ASSERT_TRUE(legacyEnabled);
    TEST_ASSERT_TRUE(written);
    TEST_ASSERT_TRUE(restored);
}

void setup()
{
    delay(2000); // Stabilizacja UART
    UNITY_BEGIN();
    RUN_TEST(test_isValidIP_accept_valid);
    RUN_TEST(test_isValidIP_reject_invalid);
    RUN_TEST(test_gateway_validation_and_selection);
    RUN_TEST(test_escape_html_preserves_special_characters_as_text);
    RUN_TEST(test_led_color_reflects_output_and_brightness);
    RUN_TEST(test_config_default_pins);
    RUN_TEST(test_config_default_timing);
    RUN_TEST(test_ap_activation_waits_for_extended_wifi_loss);
    RUN_TEST(test_startup_wifi_recovery_waits_then_grants_one_delayed_connection);
    RUN_TEST(test_startup_wifi_recovery_cancel_and_millis_wrap);
    RUN_TEST(test_internet_stability_tracks_recovery_and_periodic_success);
    RUN_TEST(test_internet_stability_handles_millis_wrap);
    RUN_TEST(test_event_log_keeps_more_than_50_entries_and_rotates_complete_lines);
    RUN_TEST(test_router_reset_timing);
    RUN_TEST(test_reset_cooldown);
    RUN_TEST(test_wifi_reconnect_requires_real_disconnect_and_interval);
    RUN_TEST(test_failure_requires_consecutive_errors_or_wifi_timeout);
    RUN_TEST(test_enabled_wifi_selection_skips_disabled_and_other_types);
    RUN_TEST(test_wifi_enabled_persistence_and_legacy_format);
    UNITY_END();
}

void loop()
{
    // Nie używamy pętli w testach jednostkowych
}
