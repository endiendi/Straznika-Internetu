#include <Arduino.h>
#include <unity.h>
#include "config.h"
#include "recovery_timing.h"
#include "WiFiConfig.h"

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
        "abc.def"};  // nie-numeryczne

    for (auto ip : invalid)
    {
        TEST_ASSERT_FALSE_MESSAGE(isValidIP(String(ip)), ip);
    }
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
    TEST_ASSERT_EQUAL(3, config.failLimit);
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
    RUN_TEST(test_config_default_pins);
    RUN_TEST(test_config_default_timing);
    RUN_TEST(test_router_reset_timing);
    RUN_TEST(test_reset_cooldown);
    RUN_TEST(test_wifi_reconnect_requires_real_disconnect_and_interval);
    RUN_TEST(test_enabled_wifi_selection_skips_disabled_and_other_types);
    RUN_TEST(test_wifi_enabled_persistence_and_legacy_format);
    UNITY_END();
}

void loop()
{
    // Nie używamy pętli w testach jednostkowych
}
