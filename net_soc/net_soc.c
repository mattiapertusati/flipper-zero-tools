#include <ctype.h>
#include <datetime/datetime.h>
#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_random.h>
#include <furi_hal_rtc.h>
#include <gui/gui.h>
#include <input/input.h>
#include <notification/notification_messages.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <storage/storage.h>
#include <string.h>

#define NETSOC_DIR     "/ext/apps_data/net_soc"
#define NETSOC_SUBNETS "/ext/apps_data/net_soc/subnets.txt"
#define NETSOC_PORTS   "/ext/apps_data/net_soc/custom_ports.txt"
#define NETSOC_STATE   "/ext/apps_data/net_soc/state.cfg"

#define MAX_CUSTOM_PORTS 16

#define PORT_SOC (1U << 0)
#define PORT_NET (1U << 1)
#define PORT_SD  (1U << 2)

typedef enum {
    TabCidr = 0,
    TabPorts,
    TabBits,
    TabDrill,
    TabCount,
} ActiveTab;

typedef enum {
    FilterAll = 0,
    FilterSoc,
    FilterNet,
    FilterSd,
    FilterCount,
} PortFilter;

typedef enum {
    DrillMix = 0,
    DrillSubnet,
    DrillPorts,
    DrillTcp,
    DrillModeCount,
} DrillMode;

typedef struct {
    uint16_t port;
    const char* proto;
    const char* service;
    const char* note;
    uint8_t flags;
} PortEntry;

typedef struct {
    uint16_t port;
    char proto[6];
    char service[14];
    char note[28];
    uint8_t flags;
} CustomPortEntry;

typedef struct {
    uint8_t oct[4];
    uint8_t prefix;
} CidrPreset;

typedef struct {
    uint8_t val;
    const char* label;
} TcpDrillItem;

typedef struct {
    DrillMode mode;
    char q_text[32];
    char opts[3][24];
    uint8_t correct_opt;
    uint8_t selected_opt;
    bool answered;
    bool last_correct;
    uint16_t score;
    uint16_t total;
    uint16_t streak;
    uint16_t best_streak;
} DrillState;

static const PortEntry kPorts[] = {
    {21,   "TCP", "FTP",        "Cleartext creds / Brute",   PORT_SOC | PORT_NET},
    {22,   "TCP", "SSH",        "Secure CLI / Brute-force",  PORT_SOC | PORT_NET},
    {23,   "TCP", "Telnet",     "Cleartext! Replace w/SSH",  PORT_SOC | PORT_NET},
    {25,   "TCP", "SMTP",       "Mail relay / Phishing",     PORT_SOC | PORT_NET},
    {49,   "TCP", "TACACS+",    "Cisco AAA device admin",    PORT_SOC | PORT_NET},
    {53,   "T/U", "DNS",        "Exfil / Tunnel / C2",       PORT_SOC | PORT_NET},
    {67,   "UDP", "DHCP Srv",   "Rogue DHCP / Starvation",   PORT_NET},
    {69,   "UDP", "TFTP",       "Cisco IOS cfg / No auth",   PORT_NET},
    {80,   "TCP", "HTTP",       "Web traffic / Cleartext",   PORT_SOC | PORT_NET},
    {88,   "T/U", "Kerberos",   "AD Auth / Kerberoasting",   PORT_SOC},
    {110,  "TCP", "POP3",       "Mail fetch / Cleartext",    PORT_NET},
    {123,  "UDP", "NTP",        "Time sync / DDoS amp",      PORT_NET},
    {135,  "TCP", "MS-RPC",     "Win enum / Lateral mov",    PORT_SOC},
    {139,  "TCP", "NetBIOS",    "Legacy SMB / Enumeration",  PORT_SOC},
    {143,  "TCP", "IMAP",       "Mail sync / Cleartext",     PORT_NET},
    {161,  "UDP", "SNMP",       "Net mgmt / Weak comm str",  PORT_SOC | PORT_NET},
    {162,  "UDP", "SNMP Trap",  "Async net device alerts",   PORT_NET},
    {179,  "TCP", "BGP",        "AS Routing / Route hijack", PORT_NET},
    {389,  "T/U", "LDAP",       "AD queries / Pass-back",    PORT_SOC},
    {443,  "TCP", "HTTPS",      "TLS Web / Encrypted C2",    PORT_SOC | PORT_NET},
    {445,  "TCP", "SMB",        "Lateral mov / Ransomware",  PORT_SOC},
    {500,  "UDP", "IKE",        "IPsec VPN Phase 1 nego",    PORT_SOC | PORT_NET},
    {514,  "UDP", "Syslog",     "SIEM log ingestion",        PORT_SOC | PORT_NET},
    {587,  "TCP", "SMTP Sub",   "Auth mail submission",      PORT_NET},
    {636,  "TCP", "LDAPS",      "Encrypted AD directory",    PORT_SOC},
    {1433, "TCP", "MSSQL",      "SQLi / xp_cmdshell",        PORT_SOC},
    {1514, "TCP", "Wazuh Agt",  "SIEM/XDR agent comms",      PORT_SOC},
    {1521, "TCP", "Oracle DB",  "TNS listener / DB enum",    PORT_SOC},
    {1701, "UDP", "L2TP",       "VPN tunnel over IPsec",     PORT_NET},
    {1812, "UDP", "RADIUS",     "AAA / 802.1X network auth", PORT_NET},
    {2049, "T/U", "NFS",        "Linux share / no_root_sq",  PORT_SOC},
    {3268, "TCP", "AD GC",      "AD Global Catalog LDAP",    PORT_SOC},
    {3306, "TCP", "MySQL",      "DB access / Brute-force",   PORT_SOC},
    {3389, "TCP", "RDP",        "Remote desk / Brute / MitM",PORT_SOC},
    {4444, "TCP", "Metasploit", "Default rev shell / C2",    PORT_SOC},
    {4500, "UDP", "IPsec-NAT",  "NAT-T VPN traversal",       PORT_NET},
    {5060, "T/U", "SIP",        "VoIP signaling / Toll frd", PORT_NET},
    {5432, "TCP", "Postgres",   "DB access / COPY RCE",      PORT_SOC},
    {5500, "TCP", "VNC-Rev",    "Reverse VNC listener",      PORT_SOC},
    {5900, "TCP", "VNC",        "Remote GUI / Weak auth",    PORT_SOC},
    {5985, "TCP", "WinRM",      "Remote PowerShell / LatMov",PORT_SOC},
    {6379, "TCP", "Redis",      "In-mem DB / Unauth RCE",    PORT_SOC},
    {6514, "TCP", "SyslogTLS",  "Encrypted SIEM transport",  PORT_SOC | PORT_NET},
    {8080, "TCP", "HTTP-Alt",   "Web proxy / App server",    PORT_SOC | PORT_NET},
    {8089, "TCP", "Splunk Mgt", "SIEM mgmt / REST API",      PORT_SOC},
    {8443, "TCP", "HTTPS-Alt",  "Admin UI / Mgmt portal",    PORT_SOC},
    {9200, "TCP", "Elastic",    "ELK HTTP / Exposed data",   PORT_SOC},
    {9997, "TCP", "SplunkFwd",  "Universal Forwarder data",  PORT_SOC},
};
#define PORT_BUILTIN_TOTAL (sizeof(kPorts) / sizeof(kPorts[0]))

static const CidrPreset kCidrPresets[] = {
    {{192, 168, 1, 0},   24},
    {{192, 168, 10, 0},  26},
    {{172, 16, 0, 0},    16},
    {{10, 0, 0, 0},      8},
    {{10, 10, 10, 0},    30},
    {{100, 64, 0, 0},    10},
};
#define CIDR_PRESET_COUNT (sizeof(kCidrPresets) / sizeof(kCidrPresets[0]))

static const char* kFilterNames[FilterCount] = {"ALL", "SOC", "CCNA", "SD"};
static const char* kDrillModeNames[DrillModeCount] = {"MIX", "SUB", "PRT", "TCP"};
static const char kTcpLetters[8] = {'C', 'E', 'U', 'A', 'P', 'R', 'S', 'F'};
static const char* kTcpNames[8] = {"CWR", "ECE", "URG", "ACK", "PSH", "RST", "SYN", "FIN"};
static const uint8_t kBitPresets[] = {0x02, 0x12, 0x14, 0x18, 0x29, 0x00, 0x03, 0xF0};
#define BIT_PRESET_COUNT (sizeof(kBitPresets) / sizeof(kBitPresets[0]))

static const TcpDrillItem kTcpDrillItems[] = {
    {0x02, "SYN (Init)"},
    {0x12, "SYN+ACK (Hndshk)"},
    {0x10, "ACK (Estab)"},
    {0x18, "PSH+ACK (Data)"},
    {0x11, "FIN+ACK (Close)"},
    {0x14, "RST+ACK (Abort)"},
    {0x04, "RST (Reset)"},
    {0x01, "FIN (Stealth Scan)"},
    {0x00, "NULL (No Flags)"},
    {0x29, "XMAS (F+P+U Scan)"},
    {0x03, "SYN+FIN (Illegal)"},
};
#define TCP_DRILL_COUNT (sizeof(kTcpDrillItems) / sizeof(kTcpDrillItems[0]))

static const char kDefaultCustomPorts[] =
    "# NetSOC Toolkit v2.0 - Custom Ports (max 16)\n"
    "# Format: PORT|PROTO|SERVICE|NOTE|TAG (SOC, CCNA, or BOTH)\n"
    "5601|TCP|Kibana|ELK SIEM dashboard UI|SOC\n"
    "8000|TCP|SplunkWeb|Splunk analyst web UI|SOC\n"
    "51820|UDP|WireGuard|Modern kernel VPN tunnel|BOTH\n";

typedef struct {
    FuriMutex* mutex;
    ActiveTab tab;

    // Tab 1: CIDR / VLSM
    uint8_t oct[4];
    uint8_t prefix;
    uint8_t ip_cursor;   // 0..3 octets, 4 prefix
    uint8_t cidr_page;   // 0=P1, 1=P2, 2=P3(VLSM)
    size_t cidr_preset_idx;
    uint32_t saved_until_tick;

    // Tab 2: Ports
    PortFilter port_filter;
    size_t port_idx;
    CustomPortEntry custom_ports[MAX_CUSTOM_PORTS];
    size_t custom_count;

    // Tab 3: Bits / TCP Flags
    uint8_t byte_val;
    uint8_t bit_cursor;  // 0 (MSB/bit7) .. 7 (LSB/bit0)
    size_t bit_preset_idx;

    // Tab 4: Drill
    DrillState drill;
} AppState;

static uint32_t random_uniform(uint32_t upper_bound) {
    if(upper_bound <= 1U) return 0U;
    uint32_t limit = UINT32_MAX - (UINT32_MAX % upper_bound);
    uint32_t r;
    do {
        r = furi_hal_random_get();
    } while(r >= limit);
    return r % upper_bound;
}

static void trim_spaces(char* s) {
    size_t len = strlen(s);
    while(len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' ||
                      s[len - 1] == '\n')) {
        s[--len] = '\0';
    }
    char* start = s;
    while(*start == ' ' || *start == '\t') start++;
    if(start != s) memmove(s, start, strlen(start) + 1);
}

static bool str_eq_ci(const char* a, const char* b) {
    while(*a && *b) {
        if(toupper((unsigned char)*a) != toupper((unsigned char)*b)) return false;
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0');
}

static uint32_t octets_to_ip(const uint8_t oct[4]) {
    return ((uint32_t)oct[0] << 24) | ((uint32_t)oct[1] << 16) | ((uint32_t)oct[2] << 8) |
           ((uint32_t)oct[3]);
}

static void ip_to_octets(uint32_t ip, uint8_t oct[4]) {
    oct[0] = (uint8_t)((ip >> 24) & 0xFFU);
    oct[1] = (uint8_t)((ip >> 16) & 0xFFU);
    oct[2] = (uint8_t)((ip >> 8) & 0xFFU);
    oct[3] = (uint8_t)(ip & 0xFFU);
}

static void format_ip(uint32_t ip, char* buf, size_t sz) {
    snprintf(
        buf,
        sz,
        "%u.%u.%u.%u",
        (unsigned)((ip >> 24) & 0xFFU),
        (unsigned)((ip >> 16) & 0xFFU),
        (unsigned)((ip >> 8) & 0xFFU),
        (unsigned)(ip & 0xFFU));
}

static const char* classify_ip(uint32_t ip) {
    uint8_t o0 = (uint8_t)((ip >> 24) & 0xFFU);
    uint8_t o1 = (uint8_t)((ip >> 16) & 0xFFU);

    if(o0 == 10U) return "Private RFC1918";
    if(o0 == 172U && o1 >= 16U && o1 <= 31U) return "Private RFC1918";
    if(o0 == 192U && o1 == 168U) return "Private RFC1918";
    if(o0 == 127U) return "Loopback RFC1122";
    if(o0 == 169U && o1 == 254U) return "APIPA Link-Local";
    if(o0 == 100U && o1 >= 64U && o1 <= 127U) return "CGNAT RFC6598";
    if(o0 >= 224U && o0 <= 239U) return "Multicast";
    if(o0 >= 240U) return "Reserved / Bcast";
    if(o0 == 0U) return "This Network";
    if((ip & 0xFFFFFF00U) == 0xC0000200U || (ip & 0xFFFFFF00U) == 0xC6336400U ||
       (ip & 0xFFFFFF00U) == 0xCB007100U) {
        return "TEST-NET Docs";
    }
    return "Public Routable";
}

// ----- Ports Helpers (Built-in + SD Custom) -----

static bool port_flags_match(uint8_t flags, PortFilter f) {
    if(f == FilterAll) return true;
    if(f == FilterSoc) return (flags & PORT_SOC) != 0;
    if(f == FilterNet) return (flags & PORT_NET) != 0;
    return (flags & PORT_SD) != 0;
}

static size_t filtered_port_count(const AppState* state, PortFilter f) {
    size_t n = 0;
    for(size_t i = 0; i < PORT_BUILTIN_TOTAL; i++) {
        if(port_flags_match(kPorts[i].flags, f)) n++;
    }
    for(size_t i = 0; i < state->custom_count; i++) {
        if(port_flags_match(state->custom_ports[i].flags, f)) n++;
    }
    return n;
}

static bool get_filtered_port(
    const AppState* state,
    PortFilter f,
    size_t idx,
    PortEntry* out) {
    size_t cur = 0;
    for(size_t i = 0; i < PORT_BUILTIN_TOTAL; i++) {
        if(port_flags_match(kPorts[i].flags, f)) {
            if(cur == idx) {
                *out = kPorts[i];
                return true;
            }
            cur++;
        }
    }
    for(size_t i = 0; i < state->custom_count; i++) {
        if(port_flags_match(state->custom_ports[i].flags, f)) {
            if(cur == idx) {
                out->port = state->custom_ports[i].port;
                out->proto = state->custom_ports[i].proto;
                out->service = state->custom_ports[i].service;
                out->note = state->custom_ports[i].note;
                out->flags = state->custom_ports[i].flags;
                return true;
            }
            cur++;
        }
    }
    return false;
}

static void load_or_create_custom_ports(AppState* state, Storage* storage) {
    File* file = storage_file_alloc(storage);
    if(!storage_file_exists(storage, NETSOC_PORTS)) {
        if(storage_file_open(file, NETSOC_PORTS, FSAM_WRITE, FSOM_CREATE_ALWAYS)) {
            storage_file_write(file, kDefaultCustomPorts, strlen(kDefaultCustomPorts));
            storage_file_close(file);
        }
    }

    state->custom_count = 0;
    if(storage_file_open(file, NETSOC_PORTS, FSAM_READ, FSOM_OPEN_EXISTING)) {
        char* buf = malloc(1537);
        if(buf) {
            size_t n = storage_file_read(file, buf, 1536);
            buf[n] = '\0';
            char* line = buf;
            while(line && *line && state->custom_count < MAX_CUSTOM_PORTS) {
                char* next = strchr(line, '\n');
                if(next) *next = '\0';
                trim_spaces(line);

                if(line[0] != '\0' && line[0] != '#') {
                    char* p1 = strchr(line, '|');
                    char* p2 = p1 ? strchr(p1 + 1, '|') : NULL;
                    char* p3 = p2 ? strchr(p2 + 1, '|') : NULL;
                    char* p4 = p3 ? strchr(p3 + 1, '|') : NULL;
                    if(p1 && p2 && p3) {
                        *p1 = '\0';
                        *p2 = '\0';
                        *p3 = '\0';
                        if(p4) *p4 = '\0';

                        char* s_port = line;
                        char* s_proto = p1 + 1;
                        char* s_svc = p2 + 1;
                        char* s_note = p3 + 1;
                        char* s_tag = p4 ? (p4 + 1) : NULL;
                        trim_spaces(s_port);
                        trim_spaces(s_proto);
                        trim_spaces(s_svc);
                        trim_spaces(s_note);
                        if(s_tag) trim_spaces(s_tag);

                        int port_num = atoi(s_port);
                        if(port_num > 0 && port_num <= 65535 && s_svc[0] != '\0') {
                            CustomPortEntry* c = &state->custom_ports[state->custom_count++];
                            c->port = (uint16_t)port_num;
                            snprintf(c->proto, sizeof(c->proto), "%.4s", s_proto);
                            snprintf(c->service, sizeof(c->service), "%.12s", s_svc);
                            snprintf(c->note, sizeof(c->note), "%.26s", s_note);
                            c->flags = PORT_SD;
                            if(!s_tag || str_eq_ci(s_tag, "BOTH")) {
                                c->flags |= (PORT_SOC | PORT_NET);
                            } else if(str_eq_ci(s_tag, "SOC")) {
                                c->flags |= PORT_SOC;
                            } else if(str_eq_ci(s_tag, "CCNA")) {
                                c->flags |= PORT_NET;
                            }
                        }
                    }
                }
                line = next ? (next + 1) : NULL;
            }
            free(buf);
        }
        storage_file_close(file);
    }
    storage_file_free(file);
}

// ----- State Persistence on SD -----

static void load_saved_state(AppState* state, Storage* storage) {
    File* file = storage_file_alloc(storage);
    if(storage_file_open(file, NETSOC_STATE, FSAM_READ, FSOM_OPEN_EXISTING)) {
        char buf[192];
        size_t n = storage_file_read(file, buf, sizeof(buf) - 1);
        buf[n] = '\0';
        storage_file_close(file);

        char* line = buf;
        while(line && *line) {
            char* next = strchr(line, '\n');
            if(next) *next = '\0';
            trim_spaces(line);
            char* eq = strchr(line, '=');
            if(eq) {
                *eq = '\0';
                const char* k = line;
                int v = atoi(eq + 1);
                if(strcmp(k, "tab") == 0 && v >= 0 && v < TabCount) state->tab = (ActiveTab)v;
                else if(strcmp(k, "o0") == 0 && v >= 0 && v <= 255) state->oct[0] = (uint8_t)v;
                else if(strcmp(k, "o1") == 0 && v >= 0 && v <= 255) state->oct[1] = (uint8_t)v;
                else if(strcmp(k, "o2") == 0 && v >= 0 && v <= 255) state->oct[2] = (uint8_t)v;
                else if(strcmp(k, "o3") == 0 && v >= 0 && v <= 255) state->oct[3] = (uint8_t)v;
                else if(strcmp(k, "pfx") == 0 && v >= 0 && v <= 32) state->prefix = (uint8_t)v;
                else if(strcmp(k, "best") == 0 && v >= 0 && v <= 9999) {
                    state->drill.best_streak = (uint16_t)v;
                }
            }
            line = next ? (next + 1) : NULL;
        }
    }
    storage_file_free(file);
}

static void save_app_state(const AppState* state, Storage* storage) {
    char buf[160];
    int len = snprintf(
        buf,
        sizeof(buf),
        "tab=%u\no0=%u\no1=%u\no2=%u\no3=%u\npfx=%u\nbest=%u\n",
        (unsigned)state->tab,
        (unsigned)state->oct[0],
        (unsigned)state->oct[1],
        (unsigned)state->oct[2],
        (unsigned)state->oct[3],
        (unsigned)state->prefix,
        (unsigned)state->drill.best_streak);
    if(len <= 0) return;

    File* file = storage_file_alloc(storage);
    if(storage_file_open(file, NETSOC_STATE, FSAM_WRITE, FSOM_CREATE_ALWAYS)) {
        storage_file_write(file, buf, (size_t)len);
        storage_file_close(file);
    }
    storage_file_free(file);
}

// ----- Bits / TCP Flags Helpers -----

static int valid_mask_bits(uint8_t v) {
    switch(v) {
    case 0:   return 0;
    case 128: return 1;
    case 192: return 2;
    case 224: return 3;
    case 240: return 4;
    case 248: return 5;
    case 252: return 6;
    case 254: return 7;
    case 255: return 8;
    default:  return -1;
    }
}

static void decode_tcp_flags(uint8_t val, char* out, size_t sz) {
    if(val == 0x00) {
        snprintf(out, sz, "TCP: NULL (Scan)");
        return;
    }
    if(val == 0x01) {
        snprintf(out, sz, "TCP: FIN (Stealth Scan)");
        return;
    }
    if(val == 0x03) {
        snprintf(out, sz, "TCP: SYN+FIN (Illegal!)");
        return;
    }
    if(val == 0x29) {
        snprintf(out, sz, "TCP: XMAS (F+P+U Scan)");
        return;
    }
    if(val == 0xFF) {
        snprintf(out, sz, "TCP: ALL 8 FLAGS!");
        return;
    }

    int count = 0;
    for(int i = 0; i < 8; i++) {
        if(val & (1U << (7 - i))) count++;
    }

    size_t pos = (size_t)snprintf(out, sz, "TCP: ");
    bool first = true;
    for(int i = 0; i < 8 && pos + 4 < sz; i++) {
        if(val & (1U << (7 - i))) {
            if(!first && pos + 1 < sz) out[pos++] = '+';
            if(count <= 3) {
                pos += (size_t)snprintf(out + pos, sz - pos, "%s", kTcpNames[i]);
            } else {
                out[pos++] = kTcpLetters[i];
                out[pos] = '\0';
            }
            first = false;
        }
    }
}

// ----- Export CIDR to SD -----

static void save_cidr_to_sd(const AppState* state, Storage* storage) {
    uint32_t ip = octets_to_ip(state->oct);
    uint32_t mask = (state->prefix == 0) ? 0U : (0xFFFFFFFFU << (32U - state->prefix));
    uint32_t wild = ~mask;
    uint32_t net = ip & mask;
    uint32_t bcast = net | wild;
    uint32_t first_h = (state->prefix >= 31) ? net : (net + 1U);
    uint32_t last_h = (state->prefix >= 31) ? bcast : (bcast - 1U);
    uint32_t usable = (state->prefix == 32) ? 1U : (state->prefix == 31) ? 2U : (wild - 1U);

    char s_ip[16], s_net[16], s_bcast[16], s_mask[16], s_wild[16], s_first[16], s_last[16];
    format_ip(ip, s_ip, sizeof(s_ip));
    format_ip(net, s_net, sizeof(s_net));
    format_ip(bcast, s_bcast, sizeof(s_bcast));
    format_ip(mask, s_mask, sizeof(s_mask));
    format_ip(wild, s_wild, sizeof(s_wild));
    format_ip(first_h, s_first, sizeof(s_first));
    format_ip(last_h, s_last, sizeof(s_last));

    DateTime dt;
    furi_hal_rtc_get_datetime(&dt);

    char buf[300];
    int len = snprintf(
        buf,
        sizeof(buf),
        "[%04u-%02u-%02u %02u:%02u:%02u] Input: %s/%u (%s)\n"
        "  Network:  %s/%u | Broadcast: %s\n"
        "  Mask:     %s | Wildcard:  %s\n"
        "  Usable:   %s - %s (%lu hosts)\n\n",
        (unsigned)dt.year,
        (unsigned)dt.month,
        (unsigned)dt.day,
        (unsigned)dt.hour,
        (unsigned)dt.minute,
        (unsigned)dt.second,
        s_ip,
        (unsigned)state->prefix,
        classify_ip(ip),
        s_net,
        (unsigned)state->prefix,
        s_bcast,
        s_mask,
        s_wild,
        s_first,
        s_last,
        (unsigned long)usable);

    if(len <= 0) return;

    File* file = storage_file_alloc(storage);
    if(storage_file_open(file, NETSOC_SUBNETS, FSAM_WRITE, FSOM_OPEN_APPEND)) {
        storage_file_write(file, buf, (size_t)len);
        storage_file_close(file);
    }
    storage_file_free(file);
}

// ----- TRNG Drill Generator (CCNA & SOC) -----

static void shuffle_drill_options(DrillState* d) {
    uint8_t perm[3] = {0, 1, 2};
    for(int i = 2; i > 0; i--) {
        int j = (int)random_uniform((uint32_t)(i + 1));
        uint8_t t = perm[i];
        perm[i] = perm[j];
        perm[j] = t;
    }

    char copy[3][24];
    memcpy(copy, d->opts, sizeof(copy));
    for(int i = 0; i < 3; i++) {
        memcpy(d->opts[i], copy[perm[i]], sizeof(d->opts[i]));
        if(perm[i] == 0) {
            d->correct_opt = (uint8_t)i;
        }
    }
}

static void generate_drill_question(AppState* state) {
    DrillState* d = &state->drill;
    d->answered = false;
    d->last_correct = false;
    d->selected_opt = 0;

    uint32_t topic = (d->mode == DrillMix) ? random_uniform(3) : (uint32_t)(d->mode - 1);

    if(topic == 0) {
        // Subnetting CCNA: prefissi /25 .. /30 su reti private
        static const uint8_t kBase[3][2] = {{192, 168}, {172, 16}, {10, 10}};
        uint32_t b = random_uniform(3);
        uint8_t o2 = (uint8_t)(1U + random_uniform(60));
        uint8_t pfx = (uint8_t)(25U + random_uniform(6)); // /25 .. /30
        uint8_t blk = (uint8_t)(1U << (32U - pfx));
        uint8_t o3 = (uint8_t)(1U + random_uniform(254));
        // Evita che l'IP sia gia esattamente il network o broadcast per rendere il quiz piu utile
        if((o3 % blk) == 0) o3 = (uint8_t)(o3 + 1U);
        if(((o3 + 1U) % blk) == 0 && blk > 2) o3 = (uint8_t)(o3 - 1U);

        uint8_t net_last = (uint8_t)(o3 & (uint8_t)(~(blk - 1U)));
        uint8_t bct_last = (uint8_t)(net_last + blk - 1U);
        uint8_t wild_last = (uint8_t)(blk - 1U);
        uint8_t hosts = (uint8_t)(blk - 2U);

        uint32_t qtype = random_uniform(4);
        if(qtype == 0) {
            // Network ID
            snprintf(
                d->q_text,
                sizeof(d->q_text),
                "Net %u.%u.%u.%u/%u?",
                (unsigned)kBase[b][0],
                (unsigned)kBase[b][1],
                (unsigned)o2,
                (unsigned)o3,
                (unsigned)pfx);
            uint8_t w1 = (uint8_t)((net_last + blk) & 0xFFU);
            uint8_t w2 = (uint8_t)((net_last - blk) & 0xFFU);
            if(w1 == net_last) w1 = (uint8_t)(net_last ^ 0x40U);
            if(w2 == net_last || w2 == w1) w2 = (uint8_t)(net_last ^ 0x20U);

            snprintf(
                d->opts[0], sizeof(d->opts[0]), ".%u.%u (/%u)", (unsigned)o2, (unsigned)net_last, (unsigned)pfx);
            snprintf(
                d->opts[1], sizeof(d->opts[1]), ".%u.%u (/%u)", (unsigned)o2, (unsigned)w1, (unsigned)pfx);
            snprintf(
                d->opts[2], sizeof(d->opts[2]), ".%u.%u (/%u)", (unsigned)o2, (unsigned)w2, (unsigned)pfx);
        } else if(qtype == 1) {
            // Broadcast
            snprintf(
                d->q_text,
                sizeof(d->q_text),
                "Bct %u.%u.%u.%u/%u?",
                (unsigned)kBase[b][0],
                (unsigned)kBase[b][1],
                (unsigned)o2,
                (unsigned)o3,
                (unsigned)pfx);
            uint8_t w1 = (uint8_t)(bct_last - 1U);
            uint8_t w2 = (uint8_t)((bct_last + blk) & 0xFFU);
            if(w2 == bct_last || w2 == w1) w2 = (uint8_t)((net_last + blk) & 0xFFU);

            snprintf(
                d->opts[0], sizeof(d->opts[0]), ".%u.%u", (unsigned)o2, (unsigned)bct_last);
            snprintf(
                d->opts[1], sizeof(d->opts[1]), ".%u.%u", (unsigned)o2, (unsigned)w1);
            snprintf(
                d->opts[2], sizeof(d->opts[2]), ".%u.%u", (unsigned)o2, (unsigned)w2);
        } else if(qtype == 2) {
            // Usable Hosts
            snprintf(d->q_text, sizeof(d->q_text), "Usable hosts in /%u?", (unsigned)pfx);
            unsigned w1 = (unsigned)blk;
            unsigned w2 = (hosts > 2) ? (unsigned)(blk / 2U - 2U) : 6U;
            if(w2 == hosts || w2 == w1) w2 = (unsigned)(blk * 2U - 2U);

            snprintf(d->opts[0], sizeof(d->opts[0]), "%u hosts", (unsigned)hosts);
            snprintf(d->opts[1], sizeof(d->opts[1]), "%u hosts", w1);
            snprintf(d->opts[2], sizeof(d->opts[2]), "%u hosts", w2);
        } else {
            // Wildcard Mask
            snprintf(d->q_text, sizeof(d->q_text), "Wildcard mask /%u?", (unsigned)pfx);
            uint8_t w1 = (uint8_t)(256U - blk); // subnet mask mistake
            uint8_t w2 = (uint8_t)blk;          // off-by-one mistake
            if(w1 == wild_last) w1 = (uint8_t)(wild_last ^ 0x10U);
            if(w2 == wild_last || w2 == w1) w2 = (uint8_t)((wild_last << 1) | 1U);

            snprintf(d->opts[0], sizeof(d->opts[0]), "0.0.0.%u", (unsigned)wild_last);
            snprintf(d->opts[1], sizeof(d->opts[1]), "0.0.0.%u", (unsigned)w1);
            snprintf(d->opts[2], sizeof(d->opts[2]), "0.0.0.%u", (unsigned)w2);
        }
    } else if(topic == 1) {
        // SOC & CCNA Ports
        size_t c = random_uniform((uint32_t)PORT_BUILTIN_TOTAL);
        size_t w1 = c;
        size_t w2 = c;
        while(w1 == c) w1 = random_uniform((uint32_t)PORT_BUILTIN_TOTAL);
        while(w2 == c || w2 == w1) w2 = random_uniform((uint32_t)PORT_BUILTIN_TOTAL);

        if(random_uniform(2) == 0) {
            snprintf(
                d->q_text,
                sizeof(d->q_text),
                "Port %u/%s service?",
                (unsigned)kPorts[c].port,
                kPorts[c].proto);
            snprintf(d->opts[0], sizeof(d->opts[0]), "%s", kPorts[c].service);
            snprintf(d->opts[1], sizeof(d->opts[1]), "%s", kPorts[w1].service);
            snprintf(d->opts[2], sizeof(d->opts[2]), "%s", kPorts[w2].service);
        } else {
            snprintf(d->q_text, sizeof(d->q_text), "Port for %s?", kPorts[c].service);
            snprintf(
                d->opts[0], sizeof(d->opts[0]), "%u/%s", (unsigned)kPorts[c].port, kPorts[c].proto);
            snprintf(
                d->opts[1],
                sizeof(d->opts[1]),
                "%u/%s",
                (unsigned)kPorts[w1].port,
                kPorts[w1].proto);
            snprintf(
                d->opts[2],
                sizeof(d->opts[2]),
                "%u/%s",
                (unsigned)kPorts[w2].port,
                kPorts[w2].proto);
        }
    } else {
        // TCP Flags / Scan Patterns
        size_t c = random_uniform((uint32_t)TCP_DRILL_COUNT);
        size_t w1 = c;
        size_t w2 = c;
        while(w1 == c) w1 = random_uniform((uint32_t)TCP_DRILL_COUNT);
        while(w2 == c || w2 == w1) w2 = random_uniform((uint32_t)TCP_DRILL_COUNT);

        uint8_t v = kTcpDrillItems[c].val;
        char bits[9];
        for(int i = 0; i < 8; i++) {
            bits[i] = (v & (1U << (7 - i))) ? '1' : '0';
        }
        bits[8] = '\0';

        snprintf(d->q_text, sizeof(d->q_text), "TCP 0x%02X (%s)?", (unsigned)v, bits);
        snprintf(d->opts[0], sizeof(d->opts[0]), "%s", kTcpDrillItems[c].label);
        snprintf(d->opts[1], sizeof(d->opts[1]), "%s", kTcpDrillItems[w1].label);
        snprintf(d->opts[2], sizeof(d->opts[2]), "%s", kTcpDrillItems[w2].label);
    }

    shuffle_drill_options(d);
}

// ----- Drawing Tabs -----

static void draw_cidr_tab(Canvas* canvas, const AppState* state) {
    uint32_t ip = octets_to_ip(state->oct);
    uint32_t mask = (state->prefix == 0) ? 0U : (0xFFFFFFFFU << (32U - state->prefix));
    uint32_t wild = ~mask;
    uint32_t net = ip & mask;
    uint32_t bcast = net | wild;
    uint32_t first_h = (state->prefix >= 31) ? net : (net + 1U);
    uint32_t last_h = (state->prefix >= 31) ? bcast : (bcast - 1U);
    uint32_t usable = (state->prefix == 32) ? 1U : (state->prefix == 31) ? 2U : (wild - 1U);

    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 2, 10, (state->cidr_page == 2) ? "1:VLSM" : "1:CIDR");

    canvas_set_font(canvas, FontSecondary);
    if(state->saved_until_tick != 0 && furi_get_tick() < state->saved_until_tick) {
        canvas_draw_str_aligned(canvas, 126, 10, AlignRight, AlignBottom, "Saved SD!");
    } else {
        char hdr[20];
        snprintf(hdr, sizeof(hdr), "P%u/3 B:Tab", (unsigned)(state->cidr_page + 1U));
        canvas_draw_str_aligned(canvas, 126, 10, AlignRight, AlignBottom, hdr);
    }
    canvas_draw_line(canvas, 0, 12, 127, 12);

    // Riga input IP/Prefix
    char ip_line[24];
    snprintf(
        ip_line,
        sizeof(ip_line),
        "%03u.%03u.%03u.%03u /%02u",
        (unsigned)state->oct[0],
        (unsigned)state->oct[1],
        (unsigned)state->oct[2],
        (unsigned)state->oct[3],
        (unsigned)state->prefix);
    canvas_set_font(canvas, FontKeyboard);
    canvas_draw_str(canvas, 7, 22, ip_line);

    if(state->cidr_page < 2) {
        static const int kFieldX[5] = {7, 31, 55, 79, 103};
        canvas_draw_box(canvas, kFieldX[state->ip_cursor], 24, 18, 2);
    } else {
        // Sottolineatura completa in modalita VLSM Step
        canvas_draw_line(canvas, 7, 24, 120, 24);
    }
    canvas_draw_line(canvas, 0, 27, 127, 27);

    canvas_set_font(canvas, FontSecondary);
    char l1[36], l2[36], l3[36], l4[36];
    char t1[16], t2[16];

    if(state->cidr_page == 0) {
        format_ip(net, t1, sizeof(t1));
        snprintf(l1, sizeof(l1), "Net: %s/%u", t1, (unsigned)state->prefix);
        format_ip(bcast, t1, sizeof(t1));
        snprintf(l2, sizeof(l2), "Bct: %s", t1);
        format_ip(mask, t1, sizeof(t1));
        snprintf(l3, sizeof(l3), "Msk: %s", t1);

        if(state->prefix == 31) {
            snprintf(l4, sizeof(l4), "Hst: 2 (RFC3021 P2P)");
        } else if(state->prefix == 32) {
            snprintf(l4, sizeof(l4), "Hst: 1 (Host Route)");
        } else {
            snprintf(l4, sizeof(l4), "Hst: %lu | OK:Pg2", (unsigned long)usable);
        }
    } else if(state->cidr_page == 1) {
        format_ip(first_h, t1, sizeof(t1));
        format_ip(last_h, t2, sizeof(t2));
        snprintf(l1, sizeof(l1), "1st: %s", t1);
        snprintf(l2, sizeof(l2), "Lst: %s", t2);
        format_ip(wild, t1, sizeof(t1));
        snprintf(l3, sizeof(l3), "Wld: %s", t1);
        snprintf(l4, sizeof(l4), "Typ: %s", classify_ip(ip));
    } else {
        // Pagina 3: VLSM Subnet Stepping & Quick Presets
        uint32_t blk = (state->prefix >= 1 && state->prefix <= 32) ? (1U << (32U - state->prefix))
                                                                   : 0U;
        uint32_t next_net = net + blk;
        uint32_t prev_net = net - blk;

        format_ip(net, t1, sizeof(t1));
        snprintf(l1, sizeof(l1), "Cur: %s/%u", t1, (unsigned)state->prefix);
        format_ip(next_net, t1, sizeof(t1));
        snprintf(l2, sizeof(l2), "Nxt: %s", t1);
        format_ip(prev_net, t1, sizeof(t1));
        snprintf(l3, sizeof(l3), "Prv: %s", t1);
        snprintf(l4, sizeof(l4), "<>:Step ^v:Pre OK:P1");
    }

    canvas_draw_str(canvas, 2, 36, l1);
    canvas_draw_str(canvas, 2, 45, l2);
    canvas_draw_str(canvas, 2, 54, l3);
    canvas_draw_str(canvas, 2, 63, l4);
}

static void draw_ports_tab(Canvas* canvas, const AppState* state) {
    size_t total = filtered_port_count(state, state->port_filter);
    size_t idx = (total > 0 && state->port_idx < total) ? state->port_idx : 0;

    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 2, 10, "2:PORTS");

    canvas_set_font(canvas, FontSecondary);
    char hdr[24];
    snprintf(
        hdr,
        sizeof(hdr),
        "%s %u/%u",
        kFilterNames[state->port_filter],
        (unsigned)(total > 0 ? (idx + 1) : 0),
        (unsigned)total);
    canvas_draw_str_aligned(canvas, 126, 10, AlignRight, AlignBottom, hdr);
    canvas_draw_line(canvas, 0, 12, 127, 12);

    PortEntry e;
    if(total == 0 || !get_filtered_port(state, state->port_filter, idx, &e)) {
        canvas_draw_str_aligned(canvas, 64, 30, AlignCenter, AlignCenter, "No SD custom ports");
        canvas_draw_str_aligned(canvas, 64, 42, AlignCenter, AlignCenter, "Edit custom_ports.txt");
    } else {
        canvas_draw_rframe(canvas, 2, 15, 124, 18, 3);
        canvas_set_font(canvas, FontPrimary);
        char title[32];
        snprintf(title, sizeof(title), "%u/%.4s %.12s", (unsigned)e.port, e.proto, e.service);
        canvas_draw_str_aligned(canvas, 64, 24, AlignCenter, AlignCenter, title);

        canvas_set_font(canvas, FontSecondary);
        char tags[32];
        snprintf(
            tags,
            sizeof(tags),
            "Tag: %s%s%s",
            (e.flags & PORT_SOC) ? "[SOC]" : "",
            (e.flags & PORT_NET) ? "[CCNA]" : "",
            (e.flags & PORT_SD) ? "[SD]" : "");
        canvas_draw_str(canvas, 2, 43, tags);
        canvas_draw_str(canvas, 2, 53, e.note);
    }

    canvas_draw_str_aligned(
        canvas, 64, 63, AlignCenter, AlignBottom, "^v:1 <>:5 OK:Filter");
}

static void draw_bits_tab(Canvas* canvas, const AppState* state) {
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 2, 10, "3:BITS/TCP");

    canvas_set_font(canvas, FontSecondary);
    int mb = valid_mask_bits(state->byte_val);
    char hdr[24];
    if(mb >= 0) {
        snprintf(hdr, sizeof(hdr), "+%db W:%u", mb, (unsigned)(255U - state->byte_val));
    } else {
        snprintf(hdr, sizeof(hdr), "Wld:%u", (unsigned)(255U - state->byte_val));
    }
    canvas_draw_str_aligned(canvas, 126, 10, AlignRight, AlignBottom, hdr);
    canvas_draw_line(canvas, 0, 12, 127, 12);

    // 8 bit boxes (MSB..LSB) + TCP flag letters
    for(uint8_t i = 0; i < 8; i++) {
        int x = 4 + (int)i * 15;
        bool bit_on = (state->byte_val & (1U << (7U - i))) != 0;
        bool selected = (state->bit_cursor == i);

        char flag_str[2] = {kTcpLetters[i], '\0'};
        canvas_set_font(canvas, FontSecondary);
        canvas_draw_str_aligned(canvas, x + 7, 22, AlignCenter, AlignBottom, flag_str);

        if(selected) {
            canvas_draw_box(canvas, x, 24, 14, 13);
            canvas_set_color(canvas, ColorWhite);
        } else {
            canvas_draw_frame(canvas, x, 24, 14, 13);
            canvas_set_color(canvas, ColorBlack);
        }
        canvas_draw_str_aligned(
            canvas, x + 7, 30, AlignCenter, AlignCenter, bit_on ? "1" : "0");
        canvas_set_color(canvas, ColorBlack);
    }

    // DEC / HEX / OCT
    char num_line[36];
    snprintf(
        num_line,
        sizeof(num_line),
        "D:%3u  H:0x%02X  O:%03o",
        (unsigned)state->byte_val,
        (unsigned)state->byte_val,
        (unsigned)state->byte_val);
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str_aligned(canvas, 64, 46, AlignCenter, AlignBottom, num_line);

    char tcp_line[36];
    decode_tcp_flags(state->byte_val, tcp_line, sizeof(tcp_line));
    canvas_draw_str_aligned(canvas, 64, 55, AlignCenter, AlignBottom, tcp_line);

    canvas_draw_str_aligned(
        canvas, 64, 63, AlignCenter, AlignBottom, "OK:Flip ^v:+/- Hold:Pre");
}

static void draw_drill_tab(Canvas* canvas, const AppState* state) {
    const DrillState* d = &state->drill;

    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 2, 10, "4:DRILL");

    canvas_set_font(canvas, FontSecondary);
    char hdr[28];
    snprintf(
        hdr,
        sizeof(hdr),
        "%s S:%u %u/%u",
        kDrillModeNames[d->mode],
        (unsigned)d->streak,
        (unsigned)d->score,
        (unsigned)d->total);
    canvas_draw_str_aligned(canvas, 126, 10, AlignRight, AlignBottom, hdr);
    canvas_draw_line(canvas, 0, 12, 127, 12);

    // Domanda
    canvas_draw_str(canvas, 2, 22, d->q_text);

    // 3 opzioni a scelta multipla
    for(uint8_t i = 0; i < 3; i++) {
        int y = 25 + (int)i * 10;
        bool is_sel = (d->selected_opt == i);
        bool is_cor = (d->correct_opt == i);

        char row[32];
        if(d->answered) {
            const char* mark = is_cor ? "[OK]" : (is_sel ? "[X] " : "    ");
            snprintf(row, sizeof(row), "%s %.20s", mark, d->opts[i]);
        } else {
            snprintf(row, sizeof(row), "%c %.22s", is_sel ? '>' : ' ', d->opts[i]);
        }

        if((!d->answered && is_sel) || (d->answered && is_cor)) {
            canvas_draw_box(canvas, 2, y, 124, 9);
            canvas_set_color(canvas, ColorWhite);
            canvas_draw_str(canvas, 4, y + 8, row);
            canvas_set_color(canvas, ColorBlack);
        } else {
            canvas_draw_str(canvas, 4, y + 8, row);
        }
    }

    // Footer
    char foot[36];
    if(d->answered) {
        snprintf(
            foot,
            sizeof(foot),
            "%s Best:%u | OK:Next",
            d->last_correct ? "CORRECT!" : "WRONG!",
            (unsigned)d->best_streak);
    } else {
        snprintf(
            foot, sizeof(foot), "^v:Sel OK:Ans <>:Mode B:Tab");
    }
    canvas_draw_str_aligned(canvas, 64, 63, AlignCenter, AlignBottom, foot);
}

static void draw_callback(Canvas* canvas, void* ctx) {
    AppState* state = ctx;
    furi_mutex_acquire(state->mutex, FuriWaitForever);

    canvas_clear(canvas);
    if(state->tab == TabCidr) {
        draw_cidr_tab(canvas, state);
    } else if(state->tab == TabPorts) {
        draw_ports_tab(canvas, state);
    } else if(state->tab == TabBits) {
        draw_bits_tab(canvas, state);
    } else {
        draw_drill_tab(canvas, state);
    }

    furi_mutex_release(state->mutex);
}

static void input_callback(InputEvent* input_event, void* ctx) {
    FuriMessageQueue* queue = ctx;
    furi_message_queue_put(queue, input_event, FuriWaitForever);
}

int32_t net_soc_app(void* p) {
    UNUSED(p);

    AppState* state = malloc(sizeof(AppState));
    memset(state, 0, sizeof(AppState));
    state->mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    state->tab = TabCidr;

    // Default CCNA
    state->oct[0] = 192;
    state->oct[1] = 168;
    state->oct[2] = 10;
    state->oct[3] = 42;
    state->prefix = 24;
    state->ip_cursor = 4;

    // Default Bits: 0x12 (SYN+ACK)
    state->byte_val = 0x12;
    state->bit_cursor = 6;
    state->bit_preset_idx = 1;

    Storage* storage = furi_record_open(RECORD_STORAGE);
    storage_simply_mkdir(storage, "/ext/apps_data");
    storage_simply_mkdir(storage, NETSOC_DIR);
    load_or_create_custom_ports(state, storage);
    load_saved_state(state, storage);
    generate_drill_question(state);

    FuriMessageQueue* queue = furi_message_queue_alloc(12, sizeof(InputEvent));
    ViewPort* view_port = view_port_alloc();
    view_port_draw_callback_set(view_port, draw_callback, state);
    view_port_input_callback_set(view_port, input_callback, queue);

    Gui* gui = furi_record_open(RECORD_GUI);
    gui_add_view_port(gui, view_port, GuiLayerFullscreen);
    NotificationApp* notifications = furi_record_open(RECORD_NOTIFICATION);

    InputEvent event;
    bool running = true;

    while(running) {
        if(furi_message_queue_get(queue, &event, 200) == FuriStatusOk) {
            if(event.key == InputKeyBack && event.type == InputTypeLong) {
                running = false;
                continue;
            }

            if(event.key == InputKeyBack && event.type == InputTypeShort) {
                furi_mutex_acquire(state->mutex, FuriWaitForever);
                state->tab = (ActiveTab)((state->tab + 1) % TabCount);
                furi_mutex_release(state->mutex);
                view_port_update(view_port);
                continue;
            }

            furi_mutex_acquire(state->mutex, FuriWaitForever);
            ActiveTab cur_tab = state->tab;
            furi_mutex_release(state->mutex);

            if(cur_tab == TabCidr) {
                if(event.type == InputTypePress || event.type == InputTypeRepeat) {
                    int step = (event.type == InputTypeRepeat) ? 10 : 1;
                    furi_mutex_acquire(state->mutex, FuriWaitForever);
                    if(state->cidr_page < 2) {
                        if(event.key == InputKeyLeft) {
                            state->ip_cursor = (state->ip_cursor + 4U) % 5U;
                        } else if(event.key == InputKeyRight) {
                            state->ip_cursor = (state->ip_cursor + 1U) % 5U;
                        } else if(event.key == InputKeyUp) {
                            if(state->ip_cursor < 4) {
                                int v = ((int)state->oct[state->ip_cursor] + step) % 256;
                                state->oct[state->ip_cursor] = (uint8_t)v;
                            } else if(state->prefix < 32) {
                                state->prefix++;
                            }
                        } else if(event.key == InputKeyDown) {
                            if(state->ip_cursor < 4) {
                                int v = (((int)state->oct[state->ip_cursor] - step) % 256 + 256) %
                                        256;
                                state->oct[state->ip_cursor] = (uint8_t)v;
                            } else if(state->prefix > 0) {
                                state->prefix--;
                            }
                        }
                    } else {
                        // Pagina 3 VLSM: <> salta Subnet, ^v cicla Preset RFC1918
                        if((event.key == InputKeyRight || event.key == InputKeyLeft) &&
                           state->prefix >= 1 && state->prefix <= 32) {
                            uint32_t mask = 0xFFFFFFFFU << (32U - state->prefix);
                            uint32_t net = octets_to_ip(state->oct) & mask;
                            uint32_t blk = 1U << (32U - state->prefix);
                            uint32_t target = (event.key == InputKeyRight) ? (net + blk)
                                                                           : (net - blk);
                            ip_to_octets(target, state->oct);
                        } else if(event.key == InputKeyUp || event.key == InputKeyDown) {
                            if(event.key == InputKeyUp) {
                                state->cidr_preset_idx =
                                    (state->cidr_preset_idx + 1) % CIDR_PRESET_COUNT;
                            } else {
                                state->cidr_preset_idx =
                                    (state->cidr_preset_idx + CIDR_PRESET_COUNT - 1) %
                                    CIDR_PRESET_COUNT;
                            }
                            memcpy(
                                state->oct,
                                kCidrPresets[state->cidr_preset_idx].oct,
                                sizeof(state->oct));
                            state->prefix = kCidrPresets[state->cidr_preset_idx].prefix;
                        }
                    }
                    furi_mutex_release(state->mutex);
                } else if(event.key == InputKeyOk && event.type == InputTypeShort) {
                    furi_mutex_acquire(state->mutex, FuriWaitForever);
                    state->cidr_page = (uint8_t)((state->cidr_page + 1U) % 3U);
                    furi_mutex_release(state->mutex);
                } else if(event.key == InputKeyOk && event.type == InputTypeLong) {
                    furi_mutex_acquire(state->mutex, FuriWaitForever);
                    save_cidr_to_sd(state, storage);
                    state->saved_until_tick = furi_get_tick() + furi_ms_to_ticks(1500);
                    furi_mutex_release(state->mutex);
                    notification_message(notifications, &sequence_single_vibro);
                    notification_message(notifications, &sequence_blink_green_100);
                }
            } else if(cur_tab == TabPorts) {
                if(event.type == InputTypePress || event.type == InputTypeRepeat) {
                    furi_mutex_acquire(state->mutex, FuriWaitForever);
                    size_t total = filtered_port_count(state, state->port_filter);
                    if(total > 0) {
                        if(event.key == InputKeyDown) {
                            state->port_idx = (state->port_idx + 1) % total;
                        } else if(event.key == InputKeyUp) {
                            state->port_idx = (state->port_idx + total - 1) % total;
                        } else if(event.key == InputKeyRight) {
                            state->port_idx = (state->port_idx + 5) % total;
                        } else if(event.key == InputKeyLeft) {
                            state->port_idx = (state->port_idx + total - (5 % total)) % total;
                        }
                    }
                    furi_mutex_release(state->mutex);
                } else if(event.key == InputKeyOk && event.type == InputTypeShort) {
                    furi_mutex_acquire(state->mutex, FuriWaitForever);
                    state->port_filter = (PortFilter)((state->port_filter + 1) % FilterCount);
                    state->port_idx = 0;
                    furi_mutex_release(state->mutex);
                } else if(event.key == InputKeyOk && event.type == InputTypeLong) {
                    furi_mutex_acquire(state->mutex, FuriWaitForever);
                    state->port_idx = 0;
                    furi_mutex_release(state->mutex);
                }
            } else if(cur_tab == TabBits) {
                if(event.type == InputTypePress || event.type == InputTypeRepeat) {
                    furi_mutex_acquire(state->mutex, FuriWaitForever);
                    if(event.key == InputKeyLeft) {
                        state->bit_cursor = (state->bit_cursor + 7U) % 8U;
                    } else if(event.key == InputKeyRight) {
                        state->bit_cursor = (state->bit_cursor + 1U) % 8U;
                    } else if(event.key == InputKeyUp) {
                        state->byte_val++;
                    } else if(event.key == InputKeyDown) {
                        state->byte_val--;
                    }
                    furi_mutex_release(state->mutex);
                } else if(event.key == InputKeyOk && event.type == InputTypeShort) {
                    furi_mutex_acquire(state->mutex, FuriWaitForever);
                    state->byte_val ^= (uint8_t)(1U << (7U - state->bit_cursor));
                    furi_mutex_release(state->mutex);
                } else if(event.key == InputKeyOk && event.type == InputTypeLong) {
                    furi_mutex_acquire(state->mutex, FuriWaitForever);
                    state->bit_preset_idx = (state->bit_preset_idx + 1) % BIT_PRESET_COUNT;
                    state->byte_val = kBitPresets[state->bit_preset_idx];
                    furi_mutex_release(state->mutex);
                    notification_message(notifications, &sequence_blink_cyan_10);
                }
            } else if(cur_tab == TabDrill) {
                if(event.type == InputTypeShort) {
                    if(event.key == InputKeyUp || event.key == InputKeyDown) {
                        furi_mutex_acquire(state->mutex, FuriWaitForever);
                        if(!state->drill.answered) {
                            if(event.key == InputKeyDown) {
                                state->drill.selected_opt =
                                    (uint8_t)((state->drill.selected_opt + 1U) % 3U);
                            } else {
                                state->drill.selected_opt =
                                    (uint8_t)((state->drill.selected_opt + 2U) % 3U);
                            }
                        }
                        furi_mutex_release(state->mutex);
                    } else if(event.key == InputKeyRight || event.key == InputKeyLeft) {
                        furi_mutex_acquire(state->mutex, FuriWaitForever);
                        if(event.key == InputKeyRight) {
                            state->drill.mode = (DrillMode)((state->drill.mode + 1) % DrillModeCount);
                        } else {
                            state->drill.mode =
                                (DrillMode)((state->drill.mode + DrillModeCount - 1) % DrillModeCount);
                        }
                        generate_drill_question(state);
                        furi_mutex_release(state->mutex);
                    } else if(event.key == InputKeyOk) {
                        bool graded = false;
                        bool ok = false;
                        furi_mutex_acquire(state->mutex, FuriWaitForever);
                        if(!state->drill.answered) {
                            graded = true;
                            state->drill.answered = true;
                            state->drill.total++;
                            ok = (state->drill.selected_opt == state->drill.correct_opt);
                            state->drill.last_correct = ok;
                            if(ok) {
                                state->drill.score++;
                                state->drill.streak++;
                                if(state->drill.streak > state->drill.best_streak) {
                                    state->drill.best_streak = state->drill.streak;
                                }
                            } else {
                                state->drill.streak = 0;
                            }
                        } else {
                            generate_drill_question(state);
                        }
                        furi_mutex_release(state->mutex);

                        if(graded) {
                            if(ok) {
                                notification_message(notifications, &sequence_blink_green_100);
                                notification_message(notifications, &sequence_single_vibro);
                            } else {
                                notification_message(notifications, &sequence_blink_red_100);
                            }
                        }
                    }
                } else if(event.key == InputKeyOk && event.type == InputTypeLong) {
                    furi_mutex_acquire(state->mutex, FuriWaitForever);
                    state->drill.score = 0;
                    state->drill.total = 0;
                    state->drill.streak = 0;
                    generate_drill_question(state);
                    furi_mutex_release(state->mutex);
                    notification_message(notifications, &sequence_blink_cyan_10);
                }
            }
        }
        view_port_update(view_port);
    }

    save_app_state(state, storage);

    view_port_enabled_set(view_port, false);
    gui_remove_view_port(gui, view_port);
    furi_record_close(RECORD_GUI);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_STORAGE);
    view_port_free(view_port);
    furi_message_queue_free(queue);
    furi_mutex_free(state->mutex);
    free(state);

    return 0;
}
