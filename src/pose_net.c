#include "pose_net.h"
#include "diagnostics.h"
#include "grenade_command.h"
#include "ladder_command.h"
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#endif
#include <stdbool.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int type;
    uint8_t ip[4], reserved[16];
    uint32_t steam_id_low, steam_id_high;
    uint8_t padding[2];
    uint16_t port;
} NetAddress;

typedef struct {
    int connected;
    NetAddress local, remote;
    /* The adapter only reads connection state and the two addresses. */
    unsigned char remaining[64];
} NetStatus;
enum { LoopbackAddress = 1, IPv4Address = 3, SteamAddress = 7 };

typedef struct {
    void (*init)(void);
    void (*status)(NetStatus *);
} NetApi;

/* The Sven 5.26 client uses the GoldSrc engine table for these entries. */
typedef struct {
    void *entries_before_net_api[86];
    const NetApi *net;
    void *entries_before_unreliable_command[10];
    int (*send_unreliable)(const char *);
} EnginePoseApi;

_Static_assert(sizeof(NetAddress) == 36, "Sven 5.26 network address ABI");
_Static_assert(offsetof(NetStatus, remote) == 40, "Sven 5.26 network status ABI");
_Static_assert(offsetof(NetAddress, steam_id_low) == 24 &&
    offsetof(NetAddress, steam_id_high) == 28, "Sven 5.26 network Steam ID ABI");
_Static_assert(offsetof(NetAddress, port) == 34, "Sven 5.26 network port ABI");

static EnginePoseApi api;
static struct in_addr *hosts;
static size_t host_count;
static uint16_t port;
static NetAddress selected_peer;
static uint64_t steam_peer, active_peer;
static uint32_t last_send, last_pose, last_stop;
static uint32_t connection;
static bool connected, loopback_only;
static bool confirmed[3];
static uint32_t confirmed_at[3];
static uint32_t last_probe;
static bool probed, sent;
static bool throw_opt_in, throw_probed, throw_confirmed;
static uint32_t throw_probe_at, throw_confirmed_at;
static bool ladder_opt_in, ladder_probed, ladder_confirmed;
static uint32_t ladder_probe_at, ladder_confirmed_at;
static bool use_cue_opt_in, use_cue_requested;
static uint32_t last_use_cue;
static enum { PoseIdle, PoseLive, PoseStopPending, PoseStopRetry } pose_state;
enum { PoseCapabilityMs = 2500, PoseVisibleMs = 650, PoseSendIntervalMs = 85,
    PoseStopRetryMs = 125, OptOutRetryMs = 250 };
static const char stop_command[] = ".svenvrpose stop";
static struct {
    NetAddress peer;
    uint32_t last_attempt, pose_sent_at;
    int (*send_reliable)(const char *);
    bool stop_pose, stop_viewing;
} opt_out;

void vr_pose_net_reset(void)
{
    connected = false;
    sent = false;
    pose_state = PoseIdle;
    memset(confirmed, 0, sizeof(confirmed));
    probed = false;
    throw_probed = throw_confirmed = false;
    ladder_probed = ladder_confirmed = false;
    use_cue_requested = false;
    opt_out.stop_pose = opt_out.stop_viewing = false;
}

/* Resolve only during client initialization. Pose sends use the engine's existing connection. */
static bool resolve_hosts(const char *name)
{
#ifdef _WIN32
    WSADATA sockets;
    if (WSAStartup(MAKEWORD(2, 2), &sockets) != 0) return false;
#endif
    struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_DGRAM};
    struct addrinfo *result = NULL;
    if (getaddrinfo(name, NULL, &hints, &result) == 0 && result) {
        size_t count = 0;
        for (const struct addrinfo *entry = result; entry; entry = entry->ai_next)
            ++count;
        hosts = calloc(count, sizeof(*hosts));
        if (hosts)
            for (const struct addrinfo *entry = result; entry; entry = entry->ai_next) {
                if (entry->ai_family != AF_INET || entry->ai_addrlen < sizeof(struct sockaddr_in)) continue;
                const struct sockaddr_in *address = (const void *)entry->ai_addr;
                hosts[host_count++] = address->sin_addr;
            }
        freeaddrinfo(result);
    }
#ifdef _WIN32
    WSACleanup();
#endif
    return host_count != 0;
}

/* Sven's Steam2 syntax names a public-universe individual desktop account.
 * The Steam2 universe numbers 0 and 1 both map to the public universe. */
static uint64_t parse_steam_peer(const char *id)
{
    if ((id[0] != '0' && id[0] != '1') || id[1] != ':' ||
        (id[2] != '0' && id[2] != '1') || id[3] != ':') return 0;
    const char *account = id + 4;
    if (!*account || account[strspn(account, "0123456789")]) return 0;
    unsigned long half = strtoul(account, NULL, 10);
    if (half > UINT32_MAX / 2) return 0;
    uint32_t number = (uint32_t)half * 2u + (unsigned)(id[2] - '0');
    return number ? (UINT64_C(0x01100001) << 32) | number : 0;
}

void vr_pose_net_unselect(void)
{
    free(hosts);
    hosts = NULL;
    host_count = 0;
    loopback_only = false;
    steam_peer = 0;
    selected_peer = (NetAddress){0};
    vr_pose_net_reset();
}

void vr_pose_net_disconnect(void)
{
    selected_peer = (NetAddress){0};
    vr_pose_net_reset();
}

void vr_pose_net_bind(const void *engine_table)
{
    vr_pose_net_unselect();
    api = (EnginePoseApi){0};
    const char *throws = getenv("SVENVR_SERVER_THROWS");
    throw_opt_in = throws && !strcmp(throws, "1");
    const char *ladder = getenv("SVENVR_LADDER_AIM");
    ladder_opt_in = ladder && (!strcmp(ladder, "head") || !strcmp(ladder, "hand"));
    const char *use_cue = getenv("SVENVR_USE_CUE");
    use_cue_opt_in = use_cue && !strcmp(use_cue, "1");
    if (!engine_table) return;

    /* Copy the two relevant entries while the engine initializes the client. */
    const unsigned char *table = engine_table;
    memcpy(&api.net, table + offsetof(EnginePoseApi, net), sizeof(api.net));
    memcpy(&api.send_unreliable, table + offsetof(EnginePoseApi, send_unreliable),
        sizeof(api.send_unreliable));
    if (!api.net || !api.net->status || !api.send_unreliable) return;
    const char *endpoint = getenv("SVENVR_POSE_SERVER");
    if (!endpoint || !*endpoint) return;

    /* In-process listen servers have a GoldSrc loopback address with no UDP port. */
    if (!strcmp(endpoint, "loopback")) {
        loopback_only = true;
        return;
    }
    if (!strncmp(endpoint, "STEAM_", 6)) {
        steam_peer = parse_steam_peer(endpoint + 6);
        if (steam_peer) return;
        goto invalid;
    }
    char name[254];
    const char *separator = strchr(endpoint, ':');
    if (!separator || separator == endpoint || (size_t)(separator - endpoint) >= sizeof(name)) goto invalid;
    const char *port_text = separator+1;
    if (!*port_text || port_text[strspn(port_text, "0123456789")]) goto invalid;
    unsigned long port_number = strtoul(port_text, NULL, 10);
    if (port_number == 0 || port_number > UINT16_MAX) goto invalid;

    size_t length = (size_t)(separator - endpoint);
    memcpy(name, endpoint, length);
    name[length] = '\0';
    if (!resolve_hosts(name)) {
        vr_log("SvenVR: could not resolve an IPv4 address for SVENVR_POSE_SERVER\n");
        return;
    }
    port = htons((uint16_t)port_number);
    return;

invalid:
    vr_log("SvenVR: use hostname:port, IPv4:port, loopback or STEAM_1:X:Y for SVENVR_POSE_SERVER\n");
}

static uint32_t accept_peer(uint64_t peer)
{
    if (!connected || active_peer != peer) {
        vr_pose_net_reset();
        active_peer = peer;
        connected = true;
        if (++connection == 0) ++connection;
    }
    return connection;
}

static uint64_t steam_id(NetAddress address)
{
    return ((uint64_t)address.steam_id_high << 32) | address.steam_id_low;
}

bool vr_pose_net_select_current(void)
{
    if (!api.net || !api.net->status || !api.send_unreliable) return false;
    NetStatus status = {0};
    api.net->status(&status);
    NetAddress peer = status.remote;
    if (!status.connected || !(peer.type == LoopbackAddress ||
        (peer.type == IPv4Address && peer.port) || (peer.type == SteamAddress && steam_id(peer))))
        return false;
    vr_pose_net_unselect();
    selected_peer = peer;
    return true;
}

static bool same_peer(NetAddress address, NetAddress peer)
{
    if (address.type != peer.type) return false;
    if (address.type == LoopbackAddress) return true;
    if (address.type == SteamAddress) return steam_id(address) == steam_id(peer);
    return address.port == peer.port && !memcmp(address.ip, peer.ip, sizeof(address.ip));
}

bool vr_pose_net_configured(void)
{
    return selected_peer.type || loopback_only || host_count || steam_peer;
}

static uint32_t pose_connection(NetAddress *address)
{
    if (!vr_pose_net_configured()) return 0;
    NetStatus status = {0};
    api.net->status(&status);
    if (address) *address = status.remote;
    if (selected_peer.type) {
        if (status.connected && same_peer(status.remote, selected_peer)) return accept_peer(0);
        vr_pose_net_disconnect();
        return 0;
    }
    if (status.connected && loopback_only && status.remote.type == LoopbackAddress)
        return accept_peer(0);
    if (status.connected && steam_peer && status.remote.type == SteamAddress) {
        uint64_t id = steam_id(status.remote);
        if (id == steam_peer) return accept_peer(id);
    }
    if (status.connected && status.remote.type == IPv4Address && status.remote.port == port) {
        for (size_t i = 0; i < host_count; ++i) {
            if (!memcmp(status.remote.ip, &hosts[i], sizeof(hosts[i])))
                return accept_peer(hosts[i].s_addr);
        }
    }
    if (connected) vr_pose_net_reset();
    return 0;
}

uint32_t vr_pose_net_connection(void)
{
    return pose_connection(NULL);
}

void vr_pose_net_accept_capability(uint32_t now_ms, unsigned version)
{
    if (version < 2 || version > 4 || !vr_pose_net_connection()) return;
    /* Newer relays also accept every earlier sender format. */
    for (unsigned i = 0; i <= version-2; ++i) {
        confirmed[i] = true;
        confirmed_at[i] = now_ms;
    }
}

static unsigned capability(uint32_t now)
{
    for (unsigned i = 3; i > 0; --i)
        if (confirmed[i-1] && now - confirmed_at[i-1] < PoseCapabilityMs) return i + 1;
    return 0;
}

void vr_pose_net_accept_throw(uint32_t now_ms)
{
    if (!vr_pose_net_connection() || !throw_opt_in || !throw_probed ||
        now_ms - throw_probe_at >= PoseCapabilityMs) return;
    throw_confirmed_at = now_ms;
    throw_confirmed = true;
}

static bool throw_is_confirmed(uint32_t now_ms)
{
    return throw_confirmed && now_ms - throw_confirmed_at < PoseCapabilityMs;
}

bool vr_pose_net_throw_ready(uint32_t now_ms)
{
    return throw_opt_in && vr_pose_net_connection() && throw_is_confirmed(now_ms);
}

void vr_pose_net_accept_ladder(uint32_t now_ms)
{
    if (!ladder_opt_in || !vr_pose_net_connection() || !ladder_probed ||
        now_ms - ladder_probe_at >= PoseCapabilityMs) return;
    ladder_confirmed_at = now_ms;
    ladder_confirmed = true;
}

bool vr_pose_net_ladder_ready(uint32_t now_ms)
{
    if (!ladder_opt_in || !vr_pose_net_connection() || capability(now_ms) != 4) return false;
    if (!ladder_probed || now_ms - ladder_probe_at >= 1000u) {
        ladder_probe_at = now_ms;
        ladder_probed = true;
        api.send_unreliable(SVENVR_LADDER_PROBE);
    }
    return ladder_confirmed && now_ms - ladder_confirmed_at < PoseCapabilityMs;
}

void vr_pose_net_request_use_cue(uint32_t now_ms)
{
    if (!use_cue_opt_in || !vr_pose_net_connection() || capability(now_ms) != 4 ||
        (use_cue_requested && now_ms - last_use_cue < 175u)) return;
    last_use_cue = now_ms;
    use_cue_requested = true;
    api.send_unreliable(".svenvrpose cue");
}

VrPoseNetStatus vr_pose_net_status(uint32_t now)
{
    uint32_t peer = vr_pose_net_connection();
    return (VrPoseNetStatus){.connection = peer, .capability = capability(now),
        .configured = vr_pose_net_configured(),
        .ladder_enabled = ladder_opt_in,
        .ladder_confirmed = peer && capability(now) == 4 &&
            ladder_confirmed && now - ladder_confirmed_at < PoseCapabilityMs,
        .throws_enabled = throw_opt_in, .throws_confirmed = peer && throw_is_confirmed(now),
        .recent_pose = pose_state == PoseLive && now - last_pose < PoseVisibleMs};
}

static bool recent_stop_supported(uint32_t now_ms)
{
    /* The relay can queue for 300 ms before the viewer's 350 ms expiry. */
    return confirmed[2] && now_ms - confirmed_at[2] < PoseCapabilityMs &&
        now_ms - last_pose < PoseVisibleMs;
}

static bool queue_pose_stop(int (*send_reliable)(const char *))
{
    return (send_reliable && send_reliable(stop_command) > 0) ||
        api.send_unreliable(stop_command) > 0;
}

void vr_pose_net_stop_sharing(uint32_t now_ms, int (*send_reliable)(const char *), uint32_t viewer_connection)
{
    NetAddress peer = {0};
    uint32_t matched = pose_connection(&peer);
    bool stop_pose = matched && pose_state != PoseIdle && recent_stop_supported(now_ms) &&
        !queue_pose_stop(send_reliable);
    uint32_t pose_sent_at = last_pose;
    vr_pose_net_unselect();
    /* Retain just enough information to finish the stop after sharing is off. */
    opt_out.peer = peer;
    opt_out.last_attempt = now_ms;
    opt_out.pose_sent_at = pose_sent_at;
    opt_out.send_reliable = send_reliable;
    opt_out.stop_pose = stop_pose;
    opt_out.stop_viewing = matched && matched == viewer_connection && send_reliable;
}

void vr_pose_net_poll(uint32_t now_ms)
{
    /* Rendering may resume before Sven queues another movement command. */
    if (pose_state == PoseStopPending || pose_state == PoseStopRetry)
        vr_pose_net_suspend(now_ms);
    if (!opt_out.stop_pose && !opt_out.stop_viewing) return;
    /* Selection is already cleared. Disconnect and sign-on also clear these retries. */
    NetStatus status = {0};
    api.net->status(&status);
    if (!status.connected || !same_peer(status.remote, opt_out.peer)) {
        opt_out.stop_pose = opt_out.stop_viewing = false;
        return;
    }
    if (now_ms - opt_out.last_attempt < OptOutRetryMs) return;
    opt_out.last_attempt = now_ms;
    if (opt_out.stop_pose &&
        (now_ms - opt_out.pose_sent_at >= PoseVisibleMs || queue_pose_stop(opt_out.send_reliable)))
        opt_out.stop_pose = false;
    if (opt_out.stop_viewing && opt_out.send_reliable(".svenvrwatch 0") > 0)
        opt_out.stop_viewing = false;
}

void vr_pose_net_suspend(uint32_t now_ms)
{
    if (pose_state == PoseIdle || !vr_pose_net_connection()) return;
    /* Finding a different matching peer can reset the sender state. */
    if (pose_state == PoseIdle) return;
    if (!recent_stop_supported(now_ms)) {
        pose_state = PoseIdle;
        return;
    }
    if (pose_state != PoseLive && now_ms - last_stop < PoseStopRetryMs) return;
    last_send = last_stop = now_ms;
    /* Only a queued stop spends one of the two network attempts. */
    if (api.send_unreliable(stop_command) > 0)
        pose_state = pose_state == PoseStopRetry ? PoseIdle : PoseStopRetry;
    else if (pose_state == PoseLive)
        pose_state = PoseStopPending;
}

bool vr_pose_hand_offset(const float point[3], int hand[3])
{
    if (!isfinite(point[0]) || !isfinite(point[1]) || !isfinite(point[2]) ||
        fabsf(point[0]) > 80 || fabsf(point[1]) > 80 || point[2] < -55 || point[2] > 80)
        return false;
    float radius_squared = point[0]*point[0] + point[1]*point[1] + point[2]*point[2];
    if (radius_squared > 85*85) return false;
    int x = (int)lroundf(point[0]), y = (int)lroundf(point[1]), z = (int)lroundf(point[2]);
    if (x*x + y*y + z*z > 85*85) {
        /* Rounding can move a valid point outside the server's sphere.
         * Round toward the origin only at that boundary. */
        x = (int)point[0];
        y = (int)point[1];
        z = (int)point[2];
    }
    hand[0] = x;
    hand[1] = y;
    hand[2] = z;
    return true;
}

bool vr_pose_format_command(char *command, size_t capacity, unsigned version, int mask, int yaw,
    const int hands[2][3], const int twist[2], const int head_tilt[2], const int wrist[2][2])
{
    if (version < 1 || version > 4 || (version == 4 && !wrist) || (!mask && version < 3)) return false;
    int written = snprintf(command, capacity, ".svenvrpose %u %d %d %d %d %d %d %d %d",
        version, mask, yaw, hands[0][0], hands[0][1], hands[0][2], hands[1][0], hands[1][1], hands[1][2]);
    if (written < 0 || (size_t)written >= capacity) return false;
    if (version >= 2) {
        size_t available = capacity - (size_t)written;
        int extra = snprintf(command + written, available, " %d %d", twist[0], twist[1]);
        if (extra < 0 || (size_t)extra >= available) return false;
        written += extra;
    }
    if (version >= 3) {
        size_t available = capacity - (size_t)written;
        int extra = snprintf(command + written, available, " %d %d", head_tilt[0], head_tilt[1]);
        if (extra < 0 || (size_t)extra >= available) return false;
        written += extra;
    }
    if (version == 4) {
        size_t available = capacity - (size_t)written;
        int extra = snprintf(command + written, available, " %d %d %d %d",
            wrist[0][0], wrist[0][1], wrist[1][0], wrist[1][1]);
        if (extra < 0 || (size_t)extra >= available) return false;
    }
    return true;
}

void vr_pose_net_send(uint32_t now_ms, int mask, int yaw, const int hands[2][3],
    const int twist[2], const int head_tilt[2],
    const int wrist[2][2])
{
    if (!vr_pose_net_connection()) return;
    if (sent && now_ms - last_send < PoseSendIntervalMs) return;
    last_send = now_ms;
    sent = true;
    unsigned version = capability(now_ms);
    if (!version) version = 1;
    if (version == 4 && !wrist) version = 3;
    if (throw_opt_in && version == 4 && (!throw_probed || now_ms - throw_probe_at >= 1000u)) {
        throw_probe_at = now_ms;
        throw_probed = true;
        api.send_unreliable(SVENVR_GRENADE_PROBE);
    }

    if (!probed || now_ms - last_probe >= 1000u) {
        /* A current relay needs one probe. Keep the older probes for discovery and downgrade. */
        if (version < 4) {
            api.send_unreliable(".svenvrpose 0");
            api.send_unreliable(".svenvrpose 0 3");
        }
        if (wrist) api.send_unreliable(".svenvrpose 0 4");
        last_probe = now_ms;
        probed = true;
    }
    char command[112];
    if (!vr_pose_format_command(command, sizeof(command), version, mask, yaw, hands, twist, head_tilt, wrist))
        return;
    /* A rejected attempt still counts toward the send rate, but cannot replace a pending stop. */
    if (api.send_unreliable(command) <= 0) return;
    pose_state = PoseLive;
    last_pose = now_ms;
}
