// Append to a temporary copy of poses.as.
// Call SvenVRTestRelayBudget from MapInit and SvenVRTestRelayBots from SvenVRRelay.
void SvenVRTestRelayBudget()
{
    const uint slots = 33; // A viewer and 31 senders, with the unused zero slot.
    Vector limit(-80, -80, -55);
    string largest = SvenVRModelPayload(99999, 32, 99999, 32767, 3, -180, 4,
        limit, limit, -180, -180, -90, -180);
    uint cost = largest.Length() + 4;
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
    if (highestBytes > g_svenVrViewerBudget || longestGap * g_svenVrRelayInterval >= 0.35f ||
        largest.Length() + 2 > 128 ||
        SvenVRBudgetAfter(g_svenVrViewerBudget, g_svenVrViewerBudget + 1) != -1)
    {
        g_Game.AlertMessage(at_logged, "SvenVR budget test FAIL: budget, packet size or timeout\n");
        return;
    }
    g_Game.AlertMessage(at_logged, "SvenVR budget test PASS: 31 senders, %1 bytes/tick, max gap %2 ms\n",
        highestBytes, int(longestGap * g_svenVrRelayInterval * 1000));
}

bool g_svenVrTickSeen = false;
EHandle g_labSender, g_labViewer;
void SvenVRTestRelayBots()
{
    if (g_svenVrTickSeen)
        return;
    g_svenVrTickSeen = true;
    CBasePlayer@ sender = g_PlayerFuncs.CreateBot("SvenVR Lab Sender");
    CBasePlayer@ viewer = g_PlayerFuncs.CreateBot("SvenVR Lab Viewer");
    if (sender is null || viewer is null)
    {
        g_Game.AlertMessage(at_logged, "SvenVR server relay lab bots unavailable\n");
        return;
    }
    g_labSender = EHandle(sender);
    g_labViewer = EHandle(viewer);
    g_Scheduler.SetTimeout("SvenVRLabQueueWave", 0.5f);
}

void SvenVRLabQueueWave()
{
    CBasePlayer@ sender = cast<CBasePlayer@>(g_labSender.GetEntity());
    CBasePlayer@ viewer = cast<CBasePlayer@>(g_labViewer.GetEntity());
    if (sender is null || viewer is null || !sender.IsAlive() || !viewer.IsConnected())
    {
        g_Game.AlertMessage(at_logged, "SvenVR server relay lab bots not active\n");
        return;
    }
    g_EntityFuncs.SetOrigin(viewer, sender.pev.origin + Vector(16, 0, 0));
    const uint slot = sender.entindex(), audience = viewer.entindex();
    g_svenVrViewers[audience] = g_labViewer;
    g_svenVrNonce[audience] = 11800;
    g_svenVrMode[audience] = 7;
    g_svenVrGeneration[slot] = 7;
    uint serial = ++g_svenVrSerial;
    g_svenVrSequence[slot] = int(serial);
    SvenVRPoseSample@ sample = g_svenVrSamples[slot];
    sample.sender = g_labSender;
    sample.serial = serial;
    sample.received = g_svenVrLastSample = g_Engine.time;
    sample.mask = 3;
    sample.left = Vector(8, -8, 24);
    sample.right = Vector(8, 8, serial == 2 ? 26 : 20);
    sample.rightTwist = 30;
    sample.pitch = 30;
    sample.fullHead = true;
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
    if (serial < 3)
    {
        SvenVRLabQueueWave();
        return;
    }
    g_Game.AlertMessage(at_logged, "SvenVR server relay lab PASS: queued wave sent to viewer slot\n");
    sender.TakeDamage(null, null, sender.pev.max_health * 10, DMG_SLASH);
    g_Scheduler.SetTimeout("SvenVRLabCheckDeath", 0.2f);
}

void SvenVRLabCheckDeath()
{
    CBasePlayer@ sender = cast<CBasePlayer@>(g_labSender.GetEntity());
    if (sender is null || sender.IsAlive())
        return;
    const uint slot = sender.entindex();
    if (g_svenVrSamples[slot].serial == 0 && g_svenVrSequence[slot] == 4 && g_svenVrGeneration[slot] == 7)
        g_Game.AlertMessage(at_logged, "SvenVR death reset lab PASS: queued pose cleared and sequence advanced\n");
}


void SvenVRLabCaptureText(CBasePlayer@ recipient, const string& in payload)
{
    CBasePlayer@ viewer = cast<CBasePlayer@>(g_labViewer.GetEntity());
    if (viewer !is null && recipient is viewer && (payload.Find("SVIK4 ") == 0 || payload.Find("SVIZ ") == 0))
        g_Game.AlertMessage(at_logged, "SvenVR test TextMsg: %1\n", payload);
}
