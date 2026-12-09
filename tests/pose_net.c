#define _POSIX_C_SOURCE 200809L
#include "pose_net.h"
#include "pose_net_fixture.h"
#include "grenade_command.h"
#include "ladder_command.h"
#include <arpa/inet.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static TestStatus current;
static unsigned sends, probes, head_probes, wrist_probes, suspends, throw_probes, ladder_probes;
static char last_command[112];
static bool reject_pose, reject_stop;
static unsigned rejected_poses, rejected_stops;
static unsigned use_cues;
static unsigned opt_out_attempts;

static void status(TestStatus *out)
{
    *out = current;
}

static int send_command(const char *command)
{
    if (!strcmp(command, ".svenvrpose cue")) {
        ++use_cues;
        return 1;
    }
    if (!strcmp(command, SVENVR_GRENADE_PROBE)) {
        ++throw_probes;
        return 1;
    }
    if (!strcmp(command, SVENVR_LADDER_PROBE)) {
        ++ladder_probes;
        return 1;
    }
    if (!strcmp(command, ".svenvrpose 0")) {
        ++probes;
        return 1;
    }
    if (!strcmp(command, ".svenvrpose 0 3")) {
        ++head_probes;
        return 1;
    }
    if (!strcmp(command, ".svenvrpose 0 4")) {
        ++wrist_probes;
        return 1;
    }
    if (!strcmp(command, ".svenvrpose stop")) {
        if (reject_stop) {
            ++rejected_stops;
            return 0;
        }
        ++suspends;
        return 1;
    }
    if (reject_pose) {
        ++rejected_poses;
        return 0;
    }
    ++sends;
    strcpy(last_command, command);
    return 1;
}

static bool check_stop_queue_pressure(void)
{
    const int hands[2][3] = {{15, 6, 14}, {19, -8, 35}};
    const int twist[2] = {0}, head[2] = {0}, wrists[2][2] = {{0}};
    unsigned queued = suspends;
    vr_pose_net_reset();
    vr_pose_net_accept_capability(7000, 4);
    vr_pose_net_send(7000, 3, 35, hands, twist, head, wrists);

    reject_stop = true;
    vr_pose_net_suspend(7001);
    vr_pose_net_suspend(7125);
    if (rejected_stops != 1 || suspends != queued || vr_pose_net_status(7125).recent_pose) return false;
    reject_stop = false;
    vr_pose_net_suspend(7126);
    if (suspends != queued + 1) return false;

    /* A refusal of the retry also leaves it pending, at the same rate limit. */
    reject_stop = true;
    vr_pose_net_suspend(7251);
    vr_pose_net_suspend(7375);
    if (rejected_stops != 2 || suspends != queued + 1) return false;
    reject_stop = false;
    vr_pose_net_suspend(7376);
    vr_pose_net_suspend(7501);
    if (suspends != queued + 2) return false;

    /* Refusals can spend the entire window, but cannot extend it. */
    vr_pose_net_send(8000, 3, 35, hands, twist, head, wrists);
    reject_stop = true;
    vr_pose_net_suspend(8001);
    vr_pose_net_suspend(8626);
    reject_stop = false;
    vr_pose_net_suspend(8751);
    return rejected_stops == 4 && suspends == queued + 2;
}

static int refuse_opt_out(const char *command)
{
    if (!strcmp(command, ".svenvrwatch 0") || !strcmp(command, ".svenvrpose stop"))
        ++opt_out_attempts;
    return 0;
}

static bool check_opt_out_connection(void)
{
    uint32_t connection = vr_pose_net_connection();
    if (!connection) return false;
    vr_pose_net_stop_sharing(21000, refuse_opt_out, connection);
    vr_pose_net_poll_opt_out(21250);
    if (opt_out_attempts != 1 || vr_pose_net_configured()) return false;

    uint16_t port = current.remote.port;
    current.remote.port = htons(27016);
    vr_pose_net_poll_opt_out(21300);
    current.remote.port = port;
    vr_pose_net_poll_opt_out(21500);
    if (opt_out_attempts != 1 || !vr_pose_net_select_current()) return false;

    /* A viewer stop from an earlier connection cannot transfer to this one. */
    vr_pose_net_stop_sharing(22000, refuse_opt_out, connection);
    vr_pose_net_poll_opt_out(22250);
    if (opt_out_attempts != 1 || !vr_pose_net_select_current()) return false;

    vr_pose_net_stop_sharing(23000, refuse_opt_out, vr_pose_net_connection());
    vr_pose_net_disconnect();
    vr_pose_net_poll_opt_out(23250);
    return opt_out_attempts == 1;
}

int main(int argc, char **argv)
{
    const TestNetApi net = {.status = status};
    const TestPoseEngine engine = {.net = &net, .send = send_command};
    const int hands[2][3] = {{15, 6, 14}, {19, -8, 35}};
    const int twist[2] = {-90, 42}, head[2] = {32, -40};
    current.connected = 1;
    current.remote.type = 3;
    current.remote.port = htons(27015);
    current.remote.ip[0] = 127;
    current.remote.ip[3] = 1;

    unsetenv("SVENVR_POSE_SERVER");
    unsetenv("SVENVR_SERVER_THROWS");
    unsetenv("SVENVR_LADDER_AIM");
    unsetenv("SVENVR_USE_CUE");
    vr_pose_net_bind(&engine);
    vr_pose_net_send(1000, 3, 35, hands, twist, head, NULL);
    if (sends || probes) return 1;
    setenv("SVENVR_POSE_SERVER", "127.0.0.1:27015", 1);
    vr_pose_net_bind(&engine);
    current.remote.port = htons(27016);
    vr_pose_net_accept_capability(1000, 3);
    vr_pose_net_send(1000, 3, 35, hands, twist, head, NULL);
    if (sends || probes) return 2;
    current.remote.port = htons(27015);
    current.connected = 0;
    vr_pose_net_send(1000, 3, 35, hands, twist, head, NULL);
    if (sends || probes) return 3;
    current.connected = 1;
    vr_pose_net_send(1000, 3, 35, hands, twist, head, NULL);
    if (sends != 1 || probes != 1 || head_probes != 1 ||
        strcmp(last_command, ".svenvrpose 1 3 35 15 6 14 19 -8 35")) return 4;
    vr_pose_net_send(1084, 3, 35, hands, twist, head, NULL);
    if (sends != 1) return 5;
    vr_pose_net_accept_capability(1085, 2);
    vr_pose_net_send(1085, 3, 35, hands, twist, head, NULL);
    if (sends != 2) return 6;
    if (strcmp(last_command, ".svenvrpose 2 3 35 15 6 14 19 -8 35 -90 42")) return 9;
    vr_pose_net_accept_capability(1170, 3);
    vr_pose_net_send(1170, 3, 35, hands, twist, head, NULL);
    if (sends != 3 || strcmp(last_command, ".svenvrpose 3 3 35 15 6 14 19 -8 35 -90 42 32 -40"))
        return 12;
    vr_pose_net_send(3670, 3, 35, hands, twist, head, NULL);
    if (probes != 2 || strcmp(last_command, ".svenvrpose 1 3 35 15 6 14 19 -8 35")) return 10;
    vr_pose_net_accept_capability(3680, 2);
    vr_pose_net_reset();
    vr_pose_net_send(3770, 3, 35, hands, twist, head, NULL);
    if (probes != 3 || strcmp(last_command, ".svenvrpose 1 3 35 15 6 14 19 -8 35")) return 11;
    vr_pose_net_send(3860, 0, 35, hands, twist, head, NULL);
    if (sends != 5) return 13;
    vr_pose_net_accept_capability(3900, 3);
    vr_pose_net_send(3950, 0, 35, hands, twist, head, NULL);
    if (sends != 6 || strcmp(last_command, ".svenvrpose 3 0 35 15 6 14 19 -8 35 -90 42 32 -40"))
        return 14;
    const int wrist[2][2] = {{-90, 180}, {89, -170}};
    vr_pose_net_send(4800, 3, 35, hands, twist, head, wrist);
    if (wrist_probes != 1 ||
        strcmp(last_command, ".svenvrpose 3 3 35 15 6 14 19 -8 35 -90 42 32 -40")) return 15;
    vr_pose_net_accept_capability(4885, 4);
    vr_pose_net_send(4885, 3, 35, hands, twist, head, wrist);
    if (wrist_probes != 1 ||
        strcmp(last_command, ".svenvrpose 4 3 35 15 6 14 19 -8 35 -90 42 32 -40 -90 180 89 -170")) return 16;
    vr_pose_net_accept_capability(7200, 3);
    vr_pose_net_send(7385, 3, 35, hands, twist, head, wrist);
    if (wrist_probes != 2 ||
        strcmp(last_command, ".svenvrpose 3 3 35 15 6 14 19 -8 35 -90 42 32 -40")) return 17;
    int offset[3];
    const float in_range[] = {16.5f, -8.5f, 35.1f};
    if (!vr_pose_hand_offset(in_range, offset) ||
        offset[0] != 17 || offset[1] != -9 || offset[2] != 35) return 7;
    const float too_far[] = {80, 50, 35}, out_of_range[] = {0, 0, -56};
    const float invalid[] = {NAN, 0, 0};
    if (vr_pose_hand_offset(too_far, offset) ||
        vr_pose_hand_offset(out_of_range, offset) ||
        vr_pose_hand_offset(invalid, offset)) return 8;
    /* A tracked point just inside the sphere must survive wire quantization. */
    const float edge[] = {68.7f, -50, 0};
    if (!vr_pose_hand_offset(edge, offset) || offset[0] != 68 || offset[1] != -50 || offset[2] != 0)
        return 29;
    const float outside[] = {69, -50, 0};
    if (vr_pose_hand_offset(outside, offset)) return 30;
    /* Rounding an out-of-range measurement inward must not revive tracking. */
    const float outside_rounded_in[] = {68.49f, -50.49f, 0};
    if (vr_pose_hand_offset(outside_rounded_in, offset)) return 31;

    setenv("SVENVR_POSE_SERVER", "localhost:27015", 1);
    vr_pose_net_bind(&engine);
    uint32_t first = vr_pose_net_connection();
    if (!first || vr_pose_net_connection() != first) return 18;
    vr_pose_net_accept_capability(8000, 4);
    current.remote.ip[3] = 2;
    unsigned prior = sends;
    vr_pose_net_send(8100, 3, 35, hands, twist, head, wrist);
    if (vr_pose_net_connection() || sends != prior) return 19;
    current.remote.ip[3] = 1;
    uint32_t rejoined = vr_pose_net_connection();
    vr_pose_net_send(8101, 3, 35, hands, twist, head, wrist);
    if (!rejoined || first == rejoined || sends != prior + 1 ||
        strcmp(last_command, ".svenvrpose 1 3 35 15 6 14 19 -8 35")) return 20;

    /* A modern reply refreshes every supported format. Subsequent probes use
       only v4; if it disappears, discovery switches back to the old sequence. */
    vr_pose_net_reset();
    unsigned old_probes = probes, old_head = head_probes, old_wrist = wrist_probes;
    vr_pose_net_send(0, 3, 35, hands, twist, head, wrist);
    if (probes != old_probes+1 || head_probes != old_head+1 || wrist_probes != old_wrist+1 ||
        strcmp(last_command, ".svenvrpose 1 3 35 15 6 14 19 -8 35")) return 25;
    vr_pose_net_accept_capability(10, 4);
    vr_pose_net_send(85, 0, 35, hands, twist, head, NULL);
    if (strcmp(last_command, ".svenvrpose 3 0 35 15 6 14 19 -8 35 -90 42 32 -40")) return 26;
    vr_pose_net_send(1000, 3, 35, hands, twist, head, wrist);
    if (probes != old_probes+1 || head_probes != old_head+1 || wrist_probes != old_wrist+2 ||
        strcmp(last_command, ".svenvrpose 4 3 35 15 6 14 19 -8 35 -90 42 32 -40 -90 180 89 -170")) return 27;
    vr_pose_net_send(2510, 3, 35, hands, twist, head, wrist);
    if (probes != old_probes+2 || head_probes != old_head+2 || wrist_probes != old_wrist+3 ||
        strcmp(last_command, ".svenvrpose 1 3 35 15 6 14 19 -8 35")) return 28;

    vr_pose_net_suspend(2515);
    if (suspends) return 31;
    vr_pose_net_accept_capability(2520, 4);
    vr_pose_net_send(2600, 3, 35, hands, twist, head, wrist);
    vr_pose_net_suspend(2601);
    vr_pose_net_suspend(2602);
    prior = sends;
    vr_pose_net_send(2685, 3, 35, hands, twist, head, wrist);
    if (suspends != 1 || sends != prior) return 32;
    vr_pose_net_send(2686, 3, 35, hands, twist, head, wrist);
    if (sends != prior+1) return 33;
    vr_pose_net_suspend(3336);
    if (suspends != 1) return 34;
    vr_pose_net_send(3337, 3, 35, hands, twist, head, wrist);
    current.remote.port = htons(27016);
    vr_pose_net_suspend(3338);
    if (suspends != 1) return 35;
    current.remote.port = htons(27015);

    /* A lost stop gets one delayed retry. Continuing to pause does not flood the relay. */
    vr_pose_net_accept_capability(4000, 4);
    vr_pose_net_send(4000, 3, 35, hands, twist, head, wrist);
    vr_pose_net_suspend(4001);
    vr_pose_net_suspend(4125);
    if (suspends != 2 || vr_pose_net_status(4125).recent_pose) return 57;
    vr_pose_net_suspend(4126);
    vr_pose_net_suspend(4251);
    if (suspends != 3) return 58;

    /* One active frame within the send interval does not replace a dropped stop. */
    vr_pose_net_send(4300, 3, 35, hands, twist, head, wrist);
    vr_pose_net_suspend(4301);
    prior = sends;
    vr_pose_net_send(4302, 3, 35, hands, twist, head, wrist);
    vr_pose_net_suspend(4426);
    if (suspends != 5 || sends != prior) return 59;

    /* Once a fresh pose is queued, the next stop starts a new pause. */
    vr_pose_net_send(4520, 3, 35, hands, twist, head, wrist);
    vr_pose_net_suspend(4521);
    vr_pose_net_send(4606, 3, 35, hands, twist, head, wrist);
    if (suspends != 6 || sends != prior+2 || !vr_pose_net_status(4606).recent_pose) return 62;
    vr_pose_net_suspend(4607);
    if (suspends != 7) return 63;

    /* Never retry a stale stop or carry one into a new connection. */
    vr_pose_net_send(4700, 3, 35, hands, twist, head, wrist);
    vr_pose_net_suspend(5300);
    vr_pose_net_suspend(5425);
    if (suspends != 8) return 60;
    vr_pose_net_send(5500, 3, 35, hands, twist, head, wrist);
    vr_pose_net_suspend(5501);
    current.connected = 0;
    vr_pose_net_suspend(5626);
    current.connected = 1;
    vr_pose_net_accept_capability(5627, 4);
    vr_pose_net_suspend(5627);
    if (suspends != 9) return 61;

    /* The engine may decline a new sample before it reaches the network. */
    vr_pose_net_reset();
    vr_pose_net_accept_capability(6000, 4);
    unsigned accepted = sends, stops = suspends;
    reject_pose = true;
    vr_pose_net_send(6000, 3, 35, hands, twist, head, wrist);
    vr_pose_net_send(6084, 3, 35, hands, twist, head, wrist);
    if (rejected_poses != 1 || sends != accepted || vr_pose_net_status(6084).recent_pose) return 64;
    vr_pose_net_suspend(6084);
    if (suspends != stops) return 65;

    reject_pose = false;
    vr_pose_net_send(6085, 3, 35, hands, twist, head, wrist);
    if (sends != accepted + 1 || !vr_pose_net_status(6085).recent_pose) return 66;
    vr_pose_net_suspend(6086);
    if (suspends != stops + 1) return 67;

    reject_pose = true;
    vr_pose_net_send(6171, 3, 35, hands, twist, head, wrist);
    if (rejected_poses != 2 || sends != accepted + 1 || vr_pose_net_status(6171).recent_pose) return 68;
    vr_pose_net_suspend(6210);
    if (suspends != stops + 1) return 69;
    vr_pose_net_suspend(6211);
    vr_pose_net_suspend(6336);
    if (suspends != stops + 2) return 70;
    reject_pose = false;
    if (!check_stop_queue_pressure()) return 77;

    const char *const invalid_endpoints[] = {"localhost", ":27015", "localhost:0",
        "localhost:65536", "localhost:+27015", "localhost:27015x", "[::1]:27015"};
    for (unsigned i = 0; i < sizeof(invalid_endpoints)/sizeof(*invalid_endpoints); ++i) {
        setenv("SVENVR_POSE_SERVER", invalid_endpoints[i], 1);
        vr_pose_net_bind(&engine);
        if (vr_pose_net_connection()) return 21;
    }

    if (argc == 2 && !strcmp(argv[1], "--multi-host")) {
        /* The isolated host fixture resolves this name to both 127.0.0.2 and 127.0.0.3. */
        setenv("SVENVR_POSE_SERVER", "svenvr.test:27015", 1);
        vr_pose_net_bind(&engine);
        if (vr_pose_net_connection()) return 22;
        current.remote.ip[3] = 2;
        first = vr_pose_net_connection();
        if (!first) return 23;
        vr_pose_net_accept_capability(9000, 4);
        current.remote.ip[3] = 3;
        rejoined = vr_pose_net_connection();
        prior = sends;
        vr_pose_net_send(9001, 3, 35, hands, twist, head, wrist);
        if (!rejoined || first == rejoined || sends != prior + 1 ||
            strcmp(last_command, ".svenvrpose 1 3 35 15 6 14 19 -8 35")) return 24;
    }

    setenv("SVENVR_POSE_SERVER", "127.0.0.1:27015", 1);
    current.remote = (TestAddress){.type = 1};
    vr_pose_net_bind(&engine);
    if (vr_pose_net_connection()) return 36;
    setenv("SVENVR_POSE_SERVER", "loopback", 1);
    vr_pose_net_bind(&engine);
    first = vr_pose_net_connection();
    if (!first || vr_pose_net_connection() != first) return 37;
    vr_pose_net_accept_capability(9500, 4);
    prior = sends;
    vr_pose_net_send(9501, 3, 35, hands, twist, head, wrist);
    if (sends != prior + 1 ||
        strcmp(last_command, ".svenvrpose 4 3 35 15 6 14 19 -8 35 -90 42 32 -40 -90 180 89 -170"))
        return 38;
    current.remote = (TestAddress){.type = 3, .ip = {127, 0, 0, 1}, .port = htons(27015)};
    vr_pose_net_send(9600, 3, 35, hands, twist, head, wrist);
    if (vr_pose_net_connection() || sends != prior + 1) return 39;
    current.remote = (TestAddress){.type = 1};
    rejoined = vr_pose_net_connection();
    vr_pose_net_send(9601, 3, 35, hands, twist, head, wrist);
    if (!rejoined || rejoined == first || sends != prior + 2 ||
        strcmp(last_command, ".svenvrpose 1 3 35 15 6 14 19 -8 35")) return 40;

    const TestAddress steam = {.type = 7, .steam_id_low = 24691357, .steam_id_high = 0x01100001};
    current.remote = steam;
    if (vr_pose_net_connection()) return 41;
    const char *const invalid_steam[] = {"STEAM_", "STEAM_1", "STEAM_1:1:", "STEAM_1:1:+12345678",
        "STEAM_1:1:12345678x", "STEAM_1:1:2159829326", "STEAM_1:1:18446744073709551616",
        "STEAM_2:1:12345678", "STEAM_1:3:12345677"};
    for (size_t i = 0; i < sizeof(invalid_steam) / sizeof(*invalid_steam); ++i) {
        setenv("SVENVR_POSE_SERVER", invalid_steam[i], 1);
        vr_pose_net_bind(&engine);
        if (vr_pose_net_connection()) return 42;
    }
    setenv("SVENVR_POSE_SERVER", "STEAM_0:1:12345678", 1);
    vr_pose_net_bind(&engine);
    if (!vr_pose_net_connection()) return 43;
    setenv("SVENVR_POSE_SERVER", "STEAM_1:1:12345678", 1);
    vr_pose_net_bind(&engine);
    first = vr_pose_net_connection();
    if (!first) return 44;
    vr_pose_net_accept_capability(9700, 4);
    prior = sends;
    vr_pose_net_send(9701, 3, 35, hands, twist, head, wrist);
    if (sends != prior + 1 || strncmp(last_command, ".svenvrpose 4 ", 14)) return 45;
    unsigned prior_wrist_probes = wrist_probes;
    current.remote.steam_id_low ^= 1u;
    vr_pose_net_send(10702, 3, 35, hands, twist, head, wrist);
    if (vr_pose_net_connection() || sends != prior + 1 || wrist_probes != prior_wrist_probes) return 46;
    current.remote = steam;
    current.remote.steam_id_high ^= UINT32_C(0x01000000);
    if (vr_pose_net_connection()) return 47;
    current.remote = steam;
    current.remote.type = 3;
    if (vr_pose_net_connection()) return 48;
    current.remote = steam;
    rejoined = vr_pose_net_connection();
    vr_pose_net_send(10703, 3, 35, hands, twist, head, wrist);
    if (!rejoined || rejoined == first || sends != prior + 2 || wrist_probes != prior_wrist_probes + 1 ||
        strcmp(last_command, ".svenvrpose 1 3 35 15 6 14 19 -8 35")) return 49;

    unsetenv("SVENVR_POSE_SERVER");
    vr_pose_net_bind(&engine);
    prior = sends;
    vr_pose_net_send(11000, 3, 35, hands, twist, head, wrist);
    if (sends != prior || vr_pose_net_configured() || !vr_pose_net_select_current()) return 50;
    vr_pose_net_send(11001, 3, 35, hands, twist, head, wrist);
    if (sends != prior + 1 || !vr_pose_net_connection()) return 51;
    current.remote.steam_id_low ^= 1u;
    vr_pose_net_send(11100, 3, 35, hands, twist, head, wrist);
    if (sends != prior + 1 || vr_pose_net_configured()) return 52;
    current.remote = steam;
    if (vr_pose_net_connection() || !vr_pose_net_select_current()) return 53;
    vr_pose_net_disconnect();
    if (vr_pose_net_configured() || vr_pose_net_connection()) return 54;
    current.remote = (TestAddress){.type = 3, .ip = {127, 0, 0, 1}, .port = htons(27015)};
    if (!vr_pose_net_select_current() || !vr_pose_net_connection()) return 55;
    current.remote.port = htons(27016);
    if (vr_pose_net_connection() || vr_pose_net_configured()) return 56;
    const float hand_origin[] = {-8.6f, 22.4f, .5f}, hand_velocity[] = {58, 102.1f, -23};
    const float unreachable[] = {60, 60, 0}, fast[] = {240, 240, 0};
    float encoded[3], hand_result[3], velocity_result[3];
    if (!vr_grenade_pack(hand_origin, hand_velocity, encoded) ||
        !vr_grenade_unpack(encoded, hand_result, velocity_result) ||
        hand_result[0] != -9 || hand_result[1] != 22 || hand_result[2] != 1 ||
        velocity_result[0] != 57 || velocity_result[1] != 102 || velocity_result[2] != -24 ||
        vr_grenade_pack(unreachable, hand_velocity, encoded) || vr_grenade_pack(hand_origin, fast, encoded))
        return 57;
    encoded[0] = 1.1f;
    if (vr_grenade_unpack(encoded, hand_result, velocity_result)) return 58;

    current.remote.port = htons(27015);
    setenv("SVENVR_POSE_SERVER", "127.0.0.1:27015", 1);
    setenv("SVENVR_SERVER_THROWS", "1", 1);
    vr_pose_net_bind(&engine);
    if (throw_probes) return 59;
    vr_pose_net_accept_throw(12000);
    vr_pose_net_send(12000, 3, 35, hands, twist, head, wrist);
    if (throw_probes || vr_pose_net_throw_ready(12000)) return 60;
    vr_pose_net_accept_capability(12085, 4);
    vr_pose_net_send(12085, 3, 35, hands, twist, head, wrist);
    if (throw_probes != 1 || vr_pose_net_throw_ready(12085)) return 61;
    vr_pose_net_accept_throw(12086);
    if (!vr_pose_net_throw_ready(12086) || vr_pose_net_throw_ready(14586)) return 62;
    vr_pose_net_accept_throw(14586);
    if (vr_pose_net_throw_ready(14586)) return 63;
    vr_pose_net_send(14600, 3, 35, hands, twist, head, wrist);
    if (throw_probes != 1) return 64;
    vr_pose_net_accept_capability(14685, 4);
    vr_pose_net_send(14685, 3, 35, hands, twist, head, wrist);
    if (throw_probes != 2) return 65;
    vr_pose_net_accept_throw(14690);
    current.remote.port = htons(27016);
    if (vr_pose_net_throw_ready(14691)) return 66;
    current.remote.port = htons(27015);
    if (vr_pose_net_throw_ready(14692)) return 67;
    float angles[3];
    if (!vr_ladder_pack(-34.07f, -90.f, encoded) || !vr_ladder_unpack(encoded, angles) ||
        angles[0] != -34.125f || angles[1] != 270.f || angles[2] != 0.f ||
        vr_ladder_pack(91.f, 0.f, encoded) || vr_ladder_pack(0.f, NAN, encoded)) return 68;
    encoded[1] = 270.01f;
    if (vr_ladder_unpack(encoded, angles)) return 69;
    vr_pose_net_accept_capability(17000, 4);
    if (vr_pose_net_ladder_ready(17000) || ladder_probes) return 70;
    setenv("SVENVR_LADDER_AIM", "head", 1);
    vr_pose_net_bind(&engine);
    vr_pose_net_accept_ladder(17000);
    if (vr_pose_net_ladder_ready(17000) || ladder_probes) return 71;
    vr_pose_net_accept_capability(17100, 4);
    if (vr_pose_net_ladder_ready(17100) || ladder_probes != 1) return 72;
    vr_pose_net_accept_ladder(17101);
    if (!vr_pose_net_ladder_ready(17102) || ladder_probes != 1) return 73;
    vr_pose_net_accept_capability(19599, 4);
    if (vr_pose_net_ladder_ready(19601) || ladder_probes != 2) return 74;
    vr_pose_net_accept_ladder(19602);
    if (!vr_pose_net_ladder_ready(19602)) return 75;
    vr_pose_net_reset();
    vr_pose_net_accept_capability(19603, 4);
    if (vr_pose_net_ladder_ready(19603) || ladder_probes != 3) return 76;
    vr_pose_net_request_use_cue(20000);
    if (use_cues || setenv("SVENVR_USE_CUE", "1", 1)) return 78;
    vr_pose_net_bind(&engine);
    vr_pose_net_request_use_cue(20000);
    vr_pose_net_accept_capability(20000, 3);
    vr_pose_net_request_use_cue(20000);
    if (use_cues) return 79;
    vr_pose_net_accept_capability(20000, 4);
    vr_pose_net_request_use_cue(20000);
    vr_pose_net_request_use_cue(20174);
    if (use_cues != 1) return 80;
    vr_pose_net_request_use_cue(20175);
    current.remote.port = htons(27016);
    vr_pose_net_request_use_cue(20350);
    current.remote.port = htons(27015);
    vr_pose_net_request_use_cue(20525);
    if (use_cues != 2) return 81;
    if (!check_opt_out_connection()) return 82;
    return 0;
}
