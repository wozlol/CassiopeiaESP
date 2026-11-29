// Wi-Fi for the handheld. Settings are entered on the device and saved in NVS, nothing is compiled in.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char ssid[33];
    int8_t rssi;
    bool open;   // no password needed
    bool known;  // its password is remembered
    bool seen;   // heard in this scan, false for a remembered network that is out of range
} net_ap_t;

typedef enum { NET_IDLE, NET_CONNECTING, NET_CONNECTED, NET_FAILED } net_state_t;

// Starts the Wi-Fi stack. If a network is saved it connects to it.
void net_init(void);
void net_unlock(void);   // after the PIN: joins the saved network, its password is encrypted
// Scans and returns up to max networks, strongest first, one entry per name. Takes a few seconds.
// Remembered networks that were not heard are added at the end, so the list always shows every one of them.
int net_scan(net_ap_t *out, int max);
// Connects to a network. With save set, the name and password are kept for the next boot.
void net_connect(const char *ssid, const char *password, bool save);
// The remembered networks, up to eight, newest first. Names and passwords are sealed with the PIN key and can only be read while it is unlocked.
// A network is added when a join with a password succeeds, so a wrong password is never kept.
bool net_known_password(const char *ssid, char *pass, size_t np);   // false when it is not remembered
void net_known_forget(const char *ssid);
void net_known_tick(void);   // call often, it remembers the network that has just connected
void net_disconnect(void);   // stops trying and drops the link
void net_forget(void);       // deletes the saved network
net_state_t net_state(void);
int net_signal_percent(void);
// Full speed radio while a big transfer runs. Counts callers, power saving comes back when the last one is done.
void net_boost(bool on);   // 0 to 100 from the signal strength, -1 when not connected
const char *net_ip(void);    // "" when not connected
const char *net_ssid(void);  // current or saved network name
bool net_has_saved(void);
const char *net_state_text(void);

// Finding a11helper on the local network.
typedef struct {
    char host[16];     // address like 192.168.1.60
    uint16_t port;     // SSH port the helper listens on
    char name[40];     // the computer's name
} net_found_t;
// Asks the network and collects answers for wait_ms. Returns how many helpers answered.
int net_discover(net_found_t *out, int max, int wait_ms);

// Radio off for sleep, and back on again with the saved network.
void net_sleep(void);
void net_wake(void);

// The handheld's own Wi-Fi network, for sharing where there is none. The name is prefix and four letters of this unit, the password is new each time.
bool net_ap_start(const char *prefix, char *ssid_out, size_t ns, char *pass_out, size_t np);
void net_ap_stop(void);
int net_ap_clients(void);   // phones joined
