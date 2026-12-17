// Append to the local server fixture. All 32 bots send and subscribe.
const uint g_crowdSlots = 33;
const uint g_crowdRounds = 20;
array<EHandle> g_crowdBots(g_crowdSlots);
array<uint> g_crowdBytes(g_crowdSlots, 0);
array<uint> g_crowdDeliveries(g_crowdSlots * g_crowdSlots, 0);
array<int> g_crowdSequence(g_crowdSlots * g_crowdSlots, 0);
array<uint> g_crowdHeights(g_crowdSlots * g_crowdSlots, 0);
array<float> g_crowdLast(g_crowdSlots * g_crowdSlots, 0);
uint g_crowdRound = 0, g_crowdSender = 0, g_crowdPeakBytes = 0;
float g_crowdLongestGap = 0;
bool g_crowdFailed = false;
CConCommand g_crowdPose("svenvrcrowdpose", "Exercise pose submission for the full roster", @SvenVRCrowdPose);

void SvenVRCrowdFail(const string& in reason)
{
    if (!g_crowdFailed) g_Game.AlertMessage(at_logged, "SvenVR crowd lab FAIL: %1\n", reason);
    g_crowdFailed = true;
}

void SvenVRCrowdPose(const CCommand@ args)
{
    SvenVRReceivePose(cast<CBasePlayer@>(g_crowdBots[g_crowdSender].GetEntity()), args);
}

void SvenVRCrowdStart()
{
    if (g_Engine.maxClients != int(g_crowdSlots - 1))
    {
        SvenVRCrowdFail("server did not allocate 32 client slots");
        return;
    }
    if (SvenVRBeamLife(1) != 1 || SvenVRBeamLife(7) != 1 || SvenVRBeamLife(8) != 2 ||
        SvenVRBeamLife(15) != 2 || SvenVRBeamLife(31) != 3 || SvenVRBeamLife(63) != 3)
    {
        SvenVRCrowdFail("stock beam lifetime does not cover the relay rotation");
        return;
    }
    Vector position;
    for (uint number = 1; number < g_crowdSlots; ++number)
    {
        CBasePlayer@ bot = g_PlayerFuncs.CreateBot("SvenVR Crowd " + number);
        if (bot is null || !bot.IsConnected())
        {
            SvenVRCrowdFail("cannot create bot " + number);
            return;
        }
        if (!bot.IsAlive()) g_PlayerFuncs.RespawnPlayer(bot, true, true);
        if (!bot.IsAlive())
        {
            SvenVRCrowdFail("cannot spawn bot " + number);
            return;
        }
        const uint slot = bot.entindex();
        g_crowdBots[slot] = EHandle(bot);
        if (number == 1) position = bot.pev.origin;
        // Keep the bots in the same clear part of the map without body collisions.
        bot.pev.solid = SOLID_NOT;
        bot.pev.movetype = MOVETYPE_NONE;
        g_EntityFuncs.SetOrigin(bot, position);
        SvenVRSetModelViewer(bot, g_svenVrCompactMode, 11799 + int(slot));
    }
    g_Scheduler.SetInterval("SvenVRCrowdPublish", 0.10f, int(g_crowdRounds));
}

void SvenVRCrowdPublish()
{
    if (g_crowdFailed) return;
    ++g_crowdRound;
    const int height = g_crowdRound <= g_crowdRounds / 2 ? 20 : 26;
    for (g_crowdSender = 1; g_crowdSender < g_crowdSlots; ++g_crowdSender)
    {
        const bool waveLeft = g_crowdSender % 2 != 0;
        const int leftHeight = waveLeft ? height : 20;
        const int rightHeight = waveLeft ? 20 : height;
        g_ConCommandSystem.ServerCommand(".svenvrcrowdpose 4 3 0 8 -8 " + leftHeight + " 8 8 " + rightHeight +
            " 0 30 30 0 -20 35 -25 50");
        if (g_svenVrSequence[g_crowdSender] != int(g_crowdRound))
        {
            SvenVRCrowdFail("pose was not accepted for slot " + g_crowdSender + " on round " + g_crowdRound);
            return;
        }
    }
    if (g_crowdRound == g_crowdRounds)
        g_Scheduler.SetTimeout("SvenVRCrowdFinish", 0.22f);
}

void SvenVRCrowdBeginTick()
{
    for (uint slot = 1; slot < g_crowdSlots; ++slot)
        g_crowdBytes[slot] = 0;
}

void SvenVRCrowdCapture(CBasePlayer@ viewer, const string& in payload, bool reliable)
{
    if (g_crowdFailed || payload.Find("SVIB ") != 0) return;
    const int source = g_svenVrPoseDigits.Find(payload.SubString(8, 1)) + 1;
    const uint audience = viewer.entindex();
    if (reliable || payload.Length() != 49 || source < 1 || uint(source) >= g_crowdSlots ||
        uint(source) == audience)
    {
        SvenVRCrowdFail("invalid compact pose envelope");
        return;
    }
    g_crowdBytes[audience] += payload.Length() + 4;
    if (g_crowdBytes[audience] > g_crowdPeakBytes) g_crowdPeakBytes = g_crowdBytes[audience];
    if (g_crowdPeakBytes > g_svenVrViewerBudget)
    {
        SvenVRCrowdFail("viewer's relay byte budget exceeded");
        return;
    }
    const uint pair = audience * g_crowdSlots + uint(source);
    int sequence = g_svenVrSequence[source];
    if (sequence <= g_crowdSequence[pair])
    {
        SvenVRCrowdFail("visibility rechecked an old pose and sent it again");
        return;
    }
    g_crowdSequence[pair] = sequence;
    if (g_crowdDeliveries[pair] > 0)
    {
        const float gap = g_Engine.time - g_crowdLast[pair];
        if (gap > g_crowdLongestGap) g_crowdLongestGap = gap;
    }
    ++g_crowdDeliveries[pair];
    g_crowdLast[pair] = g_Engine.time;
    SvenVRPoseSample@ sample = g_svenVrSamples[source];
    const uint height = (source % 2 != 0 ? sample.left.z : sample.right.z) == 26 ? 2 : 1;
    if (audience <= 2 && (g_crowdHeights[pair] & height) == 0)
        g_Game.AlertMessage(at_logged, "SvenVR crowd TextMsg %1: %2\n", audience, payload);
    g_crowdHeights[pair] |= height;
}

void SvenVRCrowdFinish()
{
    if (g_crowdFailed) return;
    uint least = g_crowdRounds;
    for (uint audience = 1; audience < g_crowdSlots; ++audience)
    {
        for (uint source = 1; source < g_crowdSlots; ++source)
        {
            if (source == audience) continue;
            const uint pair = audience * g_crowdSlots + source;
            if (g_crowdHeights[pair] != 3 || g_crowdDeliveries[pair] < g_crowdRounds / 2)
            {
                SvenVRCrowdFail("missing wave from slot " + source + " to viewer " + audience);
                return;
            }
            if (g_crowdDeliveries[pair] < least) least = g_crowdDeliveries[pair];
        }
    }
    if (g_crowdLongestGap >= 0.35f)
    {
        SvenVRCrowdFail("inter-pose gap reached the observer's tracking timeout");
        return;
    }
    g_Game.AlertMessage(at_logged,
        "SvenVR crowd lab PASS: 992 player pairs, minimum %1 poses per pair, peak %2 bytes per viewer tick, longest gap %3 ms\n",
        least, g_crowdPeakBytes, int(g_crowdLongestGap * 1000.0f + 0.5f));
}
