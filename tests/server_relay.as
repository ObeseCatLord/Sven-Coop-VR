// Append to a temporary copy of poses.as.
// Call SvenVRTestRelayBudget from MapInit and SvenVRTestRelayBots from SvenVRRelay.
void SvenVRTestRelayBudget()
{
    Vector limit(-80, -80, -55);
    string largest = SvenVRModelPayload(99999, 32, 2147483647, 32767, 3, -180, 5,
        limit, limit, -180, -180, -90, -180, -90, -180, -90, -180);
    SvenVRTestRelayBudgetFor(largest.Length() + 4, 4, "decimal");
    SvenVRPoseSample sample;
    sample.mask = 3;
    sample.left = limit;
    sample.right = limit;
    sample.yaw = -180;
    sample.leftTwist = -180;
    sample.rightTwist = -180;
    sample.roll = -180;
    sample.leftYaw = -180;
    sample.rightYaw = -180;
    sample.pitch = -90;
    sample.leftPitch = -90;
    sample.rightPitch = -90;
    string compact = SvenVRCompactPayload(99999, 64, 2147483647, 32767, sample);
    if (largest.Length() + 2 > 128 || compact != "SVIB Yaf_B_____H__DAABkBkB9BkBkB9AAAABaAABaAABaAA" ||
        SvenVRBudgetAfter(g_svenVrViewerBudget, g_svenVrViewerBudget + 1) != -1)
    {
        g_Game.AlertMessage(at_logged, "SvenVR budget test FAIL: invalid packet size or overflow (%1)\n", compact);
        return;
    }
    SvenVRTestRelayBudgetFor(compact.Length() + 4, 2, "compact");
}

void SvenVRTestRelayBudgetFor(uint cost, uint maxGap, const string& in format)
{
    const uint slots = 33; // A viewer and 31 senders, with the unused zero slot.
    array<uint> counts(slots, 0), lastDelivery(slots, 0);
    uint cursor = 1, longestGap = 0, highestBytes = 0;
    for (uint tick = 1; tick <= 200; ++tick)
    {
        int remaining = int(g_svenVrViewerBudget);
        uint slot = cursor;
        for (uint visited = 1; visited < slots; ++visited, slot = SvenVRNextSlot(slot, slots))
        {
            if (slot == 1)
                continue;
            int after = SvenVRBudgetAfter(remaining, cost);
            if (after < 0)
                break;
            remaining = after;
            ++counts[slot];
            uint gap = tick - lastDelivery[slot];
            if (gap > longestGap) longestGap = gap;
            lastDelivery[slot] = tick;
        }
        cursor = slot == cursor ? SvenVRNextSlot(slot, slots) : slot;
        uint bytes = g_svenVrViewerBudget - remaining;
        if (bytes > highestBytes) highestBytes = bytes;
    }

    // Also count the gap from the most recent delivery to the end of the run.
    for (uint slot = 2; slot < slots; ++slot)
    {
        uint gap = 200 - lastDelivery[slot];
        if (gap > longestGap) longestGap = gap;
        if (counts[slot] == 0)
        {
            g_Game.AlertMessage(at_logged, "SvenVR budget test FAIL: sender starved\n");
            return;
        }
    }
    if (highestBytes > g_svenVrViewerBudget || longestGap > maxGap)
    {
        g_Game.AlertMessage(at_logged, "SvenVR budget test FAIL: budget, packet size or timeout\n");
        return;
    }
    g_Game.AlertMessage(at_logged, "SvenVR budget test PASS: 31 %1 senders, %2 bytes/tick, max gap %3 ms\n",
        format, highestBytes, int(longestGap * g_svenVrRelayInterval * 1000));
}

bool g_svenVrTickSeen = false;
EHandle g_labSender, g_labViewer, g_labLegacy;
uint g_labLegacyPoses = 0;
uint g_labInvalidSubscriptions = 0;
uint g_labViewerConfirmations = 0;
uint g_labLegacyCapabilities = 0, g_labWristCapabilities = 0;
CConCommand g_labPoseCommand("svenvrlabpose", "Exercise the pose command parser", @SvenVRLabPoseCommand);
CConCommand g_labWatchCommand("svenvrlabwatch", "Exercise the watch command parser", @SvenVRLabWatchCommand);

void SvenVRLabWatchCommand(const CCommand@ args)
{
    SvenVRWatchFor(cast<CBasePlayer@>(g_labViewer.GetEntity()), args);
}

void SvenVRLabPoseCommand(const CCommand@ args)
{
    SvenVRReceivePose(cast<CBasePlayer@>(g_labSender.GetEntity()), args);
}

void SvenVRTestRelayBots()
{
    if (g_svenVrTickSeen)
        return;
    g_svenVrTickSeen = true;
    CBasePlayer@ sender = g_PlayerFuncs.CreateBot("SvenVR Lab Sender");
    CBasePlayer@ viewer = g_PlayerFuncs.CreateBot("SvenVR Lab Viewer");
    CBasePlayer@ legacy = g_PlayerFuncs.CreateBot("SvenVR Lab Legacy");
    if (sender is null || viewer is null || legacy is null)
    {
        g_Game.AlertMessage(at_logged, "SvenVR server relay lab bots unavailable\n");
        return;
    }
    g_labSender = EHandle(sender);
    g_labViewer = EHandle(viewer);
    g_labLegacy = EHandle(legacy);
    for (int repeat = 0; repeat < 2; ++repeat)
    {
        g_ConCommandSystem.ServerCommand(".svenvrlabpose 0");
        g_ConCommandSystem.ServerCommand(".svenvrlabpose 0 3");
        g_ConCommandSystem.ServerCommand(".svenvrlabpose 0 4");
    }
    if (g_labLegacyCapabilities != 2 || g_labWristCapabilities != 1)
    {
        g_Game.AlertMessage(at_logged, "SvenVR capability lab FAIL: unexpected replies or reliability\n");
        return;
    }
    g_Game.AlertMessage(at_logged, "SvenVR capability lab PASS: reliable wrist response and distinct probe rate limits\n");
    g_Scheduler.SetTimeout("SvenVRLabStopBeforeFirstPose", 0.35f);
}

void SvenVRLabStopBeforeFirstPose()
{
    CBasePlayer@ sender = cast<CBasePlayer@>(g_labSender.GetEntity());
    if (sender is null || !sender.IsAlive())
        return;
    const uint slot = sender.entindex();
    // Model the reliable stop reaching the parser ahead of an already queued pose.
    g_ConCommandSystem.ServerCommand(".svenvrlabpose stop");
    g_ConCommandSystem.ServerCommand(".svenvrlabpose 4 3 0 8 -8 24 8 8 20 0 30 30 0 -20 35 0 -45");
    if (g_svenVrSamples[slot].serial != 0 || g_svenVrSequence[slot] != 0)
    {
        g_Game.AlertMessage(at_logged, "SvenVR submission lab FAIL: stale first sample accepted after stop\n");
        return;
    }
    g_Game.AlertMessage(at_logged, "SvenVR early stop lab PASS: stale first sample discarded\n");
    g_Scheduler.SetTimeout("SvenVRLabRejectInvalid", 0.15f);
}

void SvenVRLabRejectInvalid()
{
    CBasePlayer@ sender = cast<CBasePlayer@>(g_labSender.GetEntity());
    if (sender is null || !sender.IsAlive())
        return;
    const uint slot = sender.entindex();
    // This sample has valid individual coordinates and an invalid point radius.
    g_ConCommandSystem.ServerCommand(".svenvrlabpose 4 3 0 80 -80 24 8 8 20 0 30 30 0 -20 35 0 -45");
    g_ConCommandSystem.ServerCommand(".svenvrlabpose 4 3 0 8 -8 24 8 8 20 0 30 30 0 -20 35 0 -45");
    if (g_svenVrSamples[slot].serial != 0 || g_svenVrSequence[slot] != 0)
    {
        g_Game.AlertMessage(at_logged, "SvenVR submission lab FAIL: invalid or rate-limited sample accepted\n");
        return;
    }
    g_Scheduler.SetTimeout("SvenVRLabQueueWave", 0.2f);
}

void SvenVRLabQueueWave()
{
    CBasePlayer@ sender = cast<CBasePlayer@>(g_labSender.GetEntity());
    CBasePlayer@ viewer = cast<CBasePlayer@>(g_labViewer.GetEntity());
    CBasePlayer@ legacy = cast<CBasePlayer@>(g_labLegacy.GetEntity());
    if (sender is null || viewer is null || legacy is null || !sender.IsAlive() ||
        !viewer.IsConnected() || !legacy.IsConnected())
    {
        g_Game.AlertMessage(at_logged, "SvenVR server relay lab bots not active\n");
        return;
    }
    g_EntityFuncs.SetOrigin(viewer, sender.pev.origin + Vector(16, 0, 0));
    g_EntityFuncs.SetOrigin(legacy, sender.pev.origin + Vector(-16, 0, 0));
    uint oldAudience = legacy.entindex();
    g_svenVrViewers[oldAudience] = g_labLegacy;
    g_svenVrNonce[oldAudience] = 11801;
    g_svenVrMode[oldAudience] = 7;
    const uint slot = sender.entindex(), audience = viewer.entindex();
    if (g_svenVrSerial == 0)
    {
        g_ConCommandSystem.ServerCommand(".svenvrlabwatch 10 11800");
        SvenVRSetModelViewer(viewer, 9, 11800);
        SvenVRSetModelViewer(legacy, 9, 11801);
        if (g_labViewerConfirmations != 0)
        {
            g_Game.AlertMessage(at_logged, "SvenVR server relay lab FAIL: legacy viewer got a modern reply\n");
            return;
        }
        g_ConCommandSystem.ServerCommand(".svenvrlabwatch 11 11800");
    }
    if (g_svenVrViewers[audience].GetEntity() !is viewer || g_svenVrNonce[audience] != 11800 ||
        g_svenVrMode[audience] != g_svenVrConfirmMode || g_labViewerConfirmations != 1)
    {
        g_Game.AlertMessage(at_logged, "SvenVR server relay lab FAIL: compact subscription refused\n");
        return;
    }
    uint serial = g_svenVrSerial + 1;
    // The first three samples validate ordered wrist rotations. The next
    // twenty form the impaired wave, with one final raised pose for death.
    bool raised = serial == 2 || (serial >= 8 && serial < 13) ||
        (serial >= 18 && serial < 23) || serial == 24;
    int height = raised ? 26 : 20;
    int pitch = serial == 1 ? 0 : (raised ? -25 : 15);
    int yaw = serial == 1 ? -45 : (raised ? 50 : 10);
    g_ConCommandSystem.ServerCommand(".svenvrlabpose 4 3 0 8 -8 24 8 8 " + height +
        " 0 30 30 0 -20 35 " + pitch + " " + yaw);
    if (g_svenVrSamples[slot].serial != serial || g_svenVrGeneration[slot] != g_EngineFuncs.GetPlayerUserId(sender.edict()) ||
        g_svenVrSequence[slot] != int(serial))
    {
        g_Game.AlertMessage(at_logged, "SvenVR submission lab FAIL: valid sample or sender identity lost\n");
        return;
    }
    if (serial == 1)
        g_Game.AlertMessage(at_logged, "SvenVR submission lab PASS: accepted command tokens and bound the server user ID\n");
    g_Scheduler.SetTimeout("SvenVRLabCheckWave", 0.2f);
}

void SvenVRLabCheckWave()
{
    CBasePlayer@ sender = cast<CBasePlayer@>(g_labSender.GetEntity());
    CBasePlayer@ viewer = cast<CBasePlayer@>(g_labViewer.GetEntity());
    if (sender is null || viewer is null)
        return;
    const uint slot = sender.entindex();
    uint serial = g_svenVrSamples[slot].serial;
    if (serial == 0 || g_svenVrDelivered[viewer.entindex() * g_svenVrViewers.length() + slot] != serial)
        return;
    if (serial < 24)
    {
        SvenVRLabQueueWave();
        return;
    }
    if (g_labLegacyPoses != 24)
    {
        g_Game.AlertMessage(at_logged, "SvenVR server relay lab FAIL: legacy viewer did not receive all old-format wave poses\n");
        return;
    }
    g_Game.AlertMessage(at_logged, "SvenVR server relay lab PASS: queued wave sent in both current and legacy formats\n");
    sender.TakeDamage(null, null, sender.pev.max_health * 10, DMG_SLASH);
    g_Scheduler.SetTimeout("SvenVRLabCheckDeath", 0.2f);
}

void SvenVRLabCheckDeath()
{
    CBasePlayer@ sender = cast<CBasePlayer@>(g_labSender.GetEntity());
    if (sender is null || sender.IsAlive())
        return;
    const uint slot = sender.entindex();
    if (g_svenVrSamples[slot].serial != 0 || g_svenVrSequence[slot] != 25 || g_svenVrGeneration[slot] != g_EngineFuncs.GetPlayerUserId(sender.edict()))
        return;
    g_Game.AlertMessage(at_logged, "SvenVR death reset lab PASS: queued pose cleared and sequence advanced\n");
    CBasePlayer@ viewer = cast<CBasePlayer@>(g_labViewer.GetEntity());
    if (viewer is null)
        return;
    SvenVRSetModelViewer(viewer, 9, 11800);
    if (g_labInvalidSubscriptions != 0 || g_labViewerConfirmations != 2)
    {
        g_Game.AlertMessage(at_logged, "SvenVR subscription check lab FAIL: active viewer was invalidated\n");
        return;
    }
    SvenVRInitializeRelay();
    SvenVRSetModelViewer(viewer, 9, 11800);
    SvenVRSetModelViewer(viewer, 9, 11800);
    if (g_labInvalidSubscriptions != 1)
    {
        g_Game.AlertMessage(at_logged, "SvenVR subscription check lab FAIL: expected one reliable reset despite duplicate checks\n");
        return;
    }
    g_Scheduler.SetTimeout("SvenVRLabCheckResetStable", 0.5f);
}

void SvenVRLabCheckResetStable()
{
    g_Game.AlertMessage(at_logged, "SvenVR subscription check lab PASS: reset viewer notified\n");
    // The harness stages the replacement during this interval. Queue the command
    // so the scheduler callback returns before the engine unloads this script.
    g_Scheduler.SetTimeout("SvenVRLabReloadPlugin", 5.0f);
}

void SvenVRLabReloadPlugin()
{
    g_EngineFuncs.ServerCommand("as_reloadplugin SvenVR\n");
}

void SvenVRLabCaptureText(CBasePlayer@ recipient, const string& in payload, bool reliable)
{
    if (recipient is g_labSender.GetEntity())
    {
        if (!reliable && (payload == "SVCP2" || payload == "SVCP3")) ++g_labLegacyCapabilities;
        if (reliable && payload == "SVCP4") ++g_labWristCapabilities;
    }
    CBasePlayer@ legacy = cast<CBasePlayer@>(g_labLegacy.GetEntity());
    if (legacy !is null && recipient is legacy && payload.Find("SVIK4 11801 ") == 0)
        ++g_labLegacyPoses;
    CBasePlayer@ viewer = cast<CBasePlayer@>(g_labViewer.GetEntity());
    if (!reliable && ((viewer !is null && recipient is viewer && payload == "SVIA 11800") ||
        (legacy !is null && recipient is legacy && payload == "SVIA 11801")))
        ++g_labViewerConfirmations;
    if (reliable && viewer !is null && recipient is viewer && payload == "SVIS 11800")
        ++g_labInvalidSubscriptions;
    if (viewer !is null && recipient is viewer && (payload.Find("SVIB ") == 0 || payload.Find("SVIZ ") == 0 ||
        (g_labViewerConfirmations == 1 && payload == "SVIA 11800")))
        g_Game.AlertMessage(at_logged, "SvenVR test TextMsg: %1\n", payload);
}
