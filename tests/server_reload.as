// Append after the ordered/impairment fixture completes, then reload this module.
EHandle g_reloadViewer, g_reloadSender;
EHandle g_unseenViewer;
uint g_reloadNotices = 0, g_reloadPoses = 0;
int g_retiredSlot = 0, g_retiredGeneration = 0;
uint g_retireNotices = 0;
uint g_glassPoses = 0, g_visibilityResets = 0;
bool g_testingVisibility = false;
int g_visibilityWindowMode = 0;
uint g_nextMapNotices = 0, g_nextMapPoses = 0;
uint g_teleportResets = 0;
uint g_unseenNotices = 0, g_nextMapRetire = 0;

CConCommand g_reloadPoseCommand("svenvrlabpose", "Exercise the pose command parser after reload", @SvenVRLabReloadPose);
CConCommand g_reloadWatchCommand("svenvrlabwatch", "Exercise the stock viewer command after reload", @SvenVRLabReloadWatch);

void SvenVRLabReloadWatch(const CCommand@ args)
{
    SvenVRWatchFor(g_PlayerFuncs.FindPlayerByName("SvenVR Lab Legacy"), args);
}

void SvenVRLabReloadPose(const CCommand@ args)
{
    SvenVRReceivePose(cast<CBasePlayer@>(g_reloadSender.GetEntity()), args);
}

void SvenVRLabReloaded()
{
    CBasePlayer@ sender = g_PlayerFuncs.FindPlayerByName("SvenVR Lab Sender");
    CBasePlayer@ viewer = g_PlayerFuncs.FindPlayerByName("SvenVR Lab Viewer");
    if (sender is null || viewer is null || !sender.IsConnected() || !viewer.IsConnected() ||
        g_svenVrSprite != 0 || g_svenVrViewers.length() != 0)
    {
        g_Game.AlertMessage(at_logged, "SvenVR live reload lab FAIL: expected the same bots and fresh plugin state\n");
        return;
    }
    CBasePlayer@ legacy = g_PlayerFuncs.FindPlayerByName("SvenVR Lab Legacy");
    CBaseEntity@ cache = g_EntityFuncs.FindEntityByTargetname(null, g_svenVrBeamCache);
    if (cache is null || cache.pev.modelindex <= 0 || cache.pev.solid != SOLID_NOT ||
        (cache.pev.effects & EF_NODRAW) == 0)
    {
        g_Game.AlertMessage(at_logged, "SvenVR live reload lab FAIL: missing hidden map sprite cache\n");
        return;
    }
    // A plugin first installed during this map would have no cache to recover.
    cache.pev.targetname = "svenvr_fixture_hidden_cache";
    g_ConCommandSystem.ServerCommand(".svenvrlabwatch 1");
    cache.pev.targetname = g_svenVrBeamCache;
    if (g_svenVrSprite != 0 || g_svenVrViewers.length() != 0)
    {
        g_Game.AlertMessage(at_logged, "SvenVR live reload lab FAIL: accepted stock watching without a cached sprite\n");
        return;
    }
    g_ConCommandSystem.ServerCommand(".svenvrlabwatch 1");
    if (legacy is null || g_svenVrViewers.length() == 0 ||
        g_svenVrViewers[legacy.entindex()].GetEntity() !is legacy || g_svenVrMode[legacy.entindex()] != 1 ||
        g_svenVrSprite != cache.pev.modelindex)
    {
        g_Game.AlertMessage(at_logged, "SvenVR live reload lab FAIL: first stock viewer command did not subscribe\n");
        return;
    }
    g_reloadViewer = EHandle(viewer);
    SvenVRSetModelViewer(viewer, 9, 11800);
    if (g_reloadNotices != 1 || g_svenVrRelayTimer is null)
    {
        g_Game.AlertMessage(at_logged, "SvenVR live reload lab FAIL: missing old subscription response or timer\n");
        return;
    }

    SvenVRSetModelViewer(viewer, 8, 11801);
    SvenVRSetModelViewer(viewer, 9, 11801);
    if (g_reloadNotices != 1)
    {
        g_Game.AlertMessage(at_logged, "SvenVR live reload lab FAIL: replacement subscription was rejected\n");
        return;
    }
    g_PlayerFuncs.RespawnPlayer(sender, true, true);
    if (!sender.IsAlive())
    {
        g_Game.AlertMessage(at_logged, "SvenVR live reload lab FAIL: sender did not respawn\n");
        return;
    }
    g_EntityFuncs.SetOrigin(viewer, sender.pev.origin + Vector(16, 0, 0));
    g_EntityFuncs.SetOrigin(legacy, sender.pev.origin + Vector(-16, 0, 0));

    g_reloadSender = EHandle(sender);
    g_ConCommandSystem.ServerCommand(".svenvrlabpose 4 3 0 8 -8 24 8 8 26 0 30 30 0 0 0 -25 50");
    g_Scheduler.SetTimeout("SvenVRLabCheckReloaded", 0.5f);
}

void SvenVRLabCheckReloaded()
{
    CBasePlayer@ sender = cast<CBasePlayer@>(g_reloadSender.GetEntity());
    if (g_reloadPoses != 1 || sender is null)
    {
        g_Game.AlertMessage(at_logged, "SvenVR live reload lab FAIL: expected one relayed pose after reload\n");
        return;
    }
    CBasePlayer@ legacy = g_PlayerFuncs.FindPlayerByName("SvenVR Lab Legacy");
    if (legacy is null ||
        g_svenVrDelivered[legacy.entindex() * g_svenVrViewers.length() + sender.entindex()] != g_svenVrSerial)
    {
        g_Game.AlertMessage(at_logged, "SvenVR live reload lab FAIL: stock viewer did not receive the beam overlay\n");
        return;
    }
    g_ConCommandSystem.ServerCommand(".svenvrlabwatch 0");
    if (g_svenVrViewers[legacy.entindex()].GetEntity() !is null)
    {
        g_Game.AlertMessage(at_logged, "SvenVR live reload lab FAIL: stock viewer could not stop watching\n");
        return;
    }
    g_Game.AlertMessage(at_logged, "SvenVR live reload lab PASS: stock viewer received the beam overlay and opted out\n");
    g_Game.AlertMessage(at_logged, "SvenVR live reload lab PASS: first full wrist pose relayed to the original viewer\n");
    // Fill the four-slot fixture before dropping the sender so the replacement
    // has to reuse its slot even if the engine prefers untouched slots.
    if (g_PlayerFuncs.CreateBot("SvenVR Lab Filler") is null)
    {
        g_Game.AlertMessage(at_logged, "SvenVR slot reuse lab FAIL: could not fill the spare slot\n");
        return;
    }
    g_retiredSlot = sender.entindex();
    g_retiredGeneration = g_EngineFuncs.GetPlayerUserId(sender.edict());
    g_EngineFuncs.ServerCommand("kick \"SvenVR Lab Sender\"\n");
    g_Scheduler.SetTimeout("SvenVRLabReplaceSender", 0.25f);
}

void SvenVRLabReplaceSender()
{
    if (g_retireNotices != 1 || g_svenVrSamples[g_retiredSlot].serial != 0 ||
        g_svenVrGeneration[g_retiredSlot] != 0)
    {
        g_Game.AlertMessage(at_logged, "SvenVR slot reuse lab FAIL: disconnect did not retire the original player\n");
        return;
    }
    CBasePlayer@ replacement = g_PlayerFuncs.CreateBot("SvenVR Lab Replacement");
    CBasePlayer@ viewer = cast<CBasePlayer@>(g_reloadViewer.GetEntity());
    if (replacement is null || viewer is null || replacement.entindex() != g_retiredSlot ||
        g_EngineFuncs.GetPlayerUserId(replacement.edict()) <= g_retiredGeneration)
    {
        g_Game.AlertMessage(at_logged, "SvenVR slot reuse lab FAIL: expected a new user ID in the same slot\n");
        return;
    }
    g_EntityFuncs.SetOrigin(viewer, replacement.pev.origin + Vector(16, 0, 0));
    g_reloadSender = EHandle(replacement);
    g_ConCommandSystem.ServerCommand(".svenvrlabpose 4 3 0 8 -8 24 8 8 20 0 30 30 0 -20 35 15 10");
    g_Scheduler.SetTimeout("SvenVRLabCheckReplacement", 0.25f);
}

void SvenVRLabCheckReplacement()
{
    if (g_reloadPoses == 2 && g_svenVrSequence[g_retiredSlot] == 1)
    {
        g_Game.AlertMessage(at_logged, "SvenVR slot reuse lab PASS: same slot, fresh sender and first full wrist pose\n");
        SvenVRLabCheckVisibility();
    }
    else
        g_Game.AlertMessage(at_logged, "SvenVR slot reuse lab FAIL: replacement pose was not relayed\n");
}

void SvenVRLabCheckVisibility()
{
    CBasePlayer@ sender = cast<CBasePlayer@>(g_reloadSender.GetEntity());
    CBasePlayer@ viewer = cast<CBasePlayer@>(g_reloadViewer.GetEntity());
    // The stock svencoop1 window spans X=-224 to -206 at these Y and Z coordinates.
    CBaseEntity@ window = g_EntityFuncs.FindEntityByString(null, "model", "*29");
    if (sender is null || viewer is null || window is null)
    {
        g_Game.AlertMessage(at_logged, "SvenVR visibility lab FAIL: missing player or stock window\n");
        return;
    }
    g_EntityFuncs.SetOrigin(viewer, Vector(-266, -112, -256 - viewer.pev.view_ofs.z));
    g_EntityFuncs.SetOrigin(sender, Vector(-174, -112, -252 - sender.pev.view_ofs.z));
    TraceResult ordinary;
    g_Utility.TraceLine(viewer.EyePosition(), sender.EyePosition() - Vector(0,0,4),
        ignore_monsters, dont_ignore_glass, viewer.edict(), ordinary);
    if (ordinary.flFraction == 1 || g_EntityFuncs.Instance(ordinary.pHit) !is window)
    {
        g_Game.AlertMessage(at_logged, "SvenVR visibility lab FAIL: ordinary trace did not hit the stock window\n");
        return;
    }

    g_testingVisibility = true;
    viewer.pev.movetype = sender.pev.movetype = MOVETYPE_NONE;
    const Vector nearby = viewer.pev.origin;
    g_EntityFuncs.SetOrigin(viewer, nearby + Vector(-900, 0, 0));
    g_ConCommandSystem.ServerCommand(".svenvrlabpose 4 3 0 8 -8 24 8 8 26 0 30 30 0 -20 35 -25 50");
    SvenVRRelay();
    if (g_glassPoses != 0)
    {
        g_Game.AlertMessage(at_logged, "SvenVR visibility lab FAIL: out-of-range viewer received a wrist pose\n");
        return;
    }
    g_EntityFuncs.SetOrigin(viewer, nearby);
    SvenVRRelay();
    if (g_glassPoses != 1)
    {
        g_Game.AlertMessage(at_logged, "SvenVR visibility lab FAIL: viewer entered range but the fresh wrist pose was lost\n");
        return;
    }

    SvenVRRelay();
    if (g_glassPoses != 1)
    {
        g_Game.AlertMessage(at_logged, "SvenVR visibility lab FAIL: entering range delivered the same pose twice\n");
        return;
    }

    g_Scheduler.SetTimeout("SvenVRLabHideWithoutNewPose", 0.08f);
    g_visibilityResets = 0;
}

void SvenVRLabHideWithoutNewPose()
{
    CBaseEntity@ window = g_EntityFuncs.FindEntityByString(null, "model", "*29");
    if (window is null)
    {
        g_Game.AlertMessage(at_logged, "SvenVR visibility lab FAIL: missing stock window before cover test\n");
        return;
    }
    g_visibilityWindowMode = window.pev.rendermode;
    window.pev.rendermode = kRenderNormal;
    g_Scheduler.SetTimeout("SvenVRLabCheckCovered", 0.18f);
}

void SvenVRLabCheckCovered()
{
    CBaseEntity@ window = g_EntityFuncs.FindEntityByString(null, "model", "*29");
    if (window is null)
    {
        g_Game.AlertMessage(at_logged, "SvenVR visibility lab FAIL: missing stock window after cover test\n");
        return;
    }
    window.pev.rendermode = g_visibilityWindowMode;
    SvenVRRelay();
    if (g_glassPoses != 1 || g_visibilityResets != 1)
    {
        g_Game.AlertMessage(at_logged, "SvenVR visibility lab FAIL: an opaque window must reset the already delivered pose without a new sample\n");
        return;
    }
    g_Scheduler.SetTimeout("SvenVRLabCheckUncovered", 0.14f);
}

void SvenVRLabCheckUncovered()
{
    SvenVRRelay();
    if (g_glassPoses != 1 || g_visibilityResets != 1)
    {
        g_Game.AlertMessage(at_logged, "SvenVR visibility lab FAIL: opening the window replayed a discarded pose\n");
        return;
    }
    g_ConCommandSystem.ServerCommand(".svenvrlabpose 4 3 0 8 -8 24 8 8 20 0 30 30 0 -20 35 -25 50");
    SvenVRRelay();
    SvenVRRelay();
    if (g_glassPoses != 2)
    {
        g_Game.AlertMessage(at_logged, "SvenVR visibility lab FAIL: uncovering a fresh wrist pose did not deliver it once\n");
        return;
    }
    g_Scheduler.SetTimeout("SvenVRLabLeaveRange", 0.33f);
}

void SvenVRLabLeaveRange()
{
    CBasePlayer@ viewer = cast<CBasePlayer@>(g_reloadViewer.GetEntity());
    CBasePlayer@ sender = cast<CBasePlayer@>(g_reloadSender.GetEntity());
    if (viewer is null || sender is null ||
        g_Engine.time - g_svenVrSamples[sender.entindex()].received <= g_svenVrQueuedLifetime)
    {
        g_Game.AlertMessage(at_logged, "SvenVR visibility lab FAIL: missing players or sample still queued\n");
        return;
    }
    g_EntityFuncs.SetOrigin(viewer, viewer.pev.origin + Vector(-900, 0, 0));
    g_Scheduler.SetTimeout("SvenVRLabCheckLeftRange", 0.18f);
}

void SvenVRLabCheckLeftRange()
{
    if (g_glassPoses != 2 || g_visibilityResets != 2)
    {
        g_Game.AlertMessage(at_logged, "SvenVR visibility lab FAIL: leaving range must reset the already delivered pose after queue expiry\n");
        return;
    }
    g_Scheduler.SetTimeout("SvenVRLabCheckRangeExpiry", 0.35f);
}

void SvenVRLabCheckRangeExpiry()
{
    CBasePlayer@ viewer = cast<CBasePlayer@>(g_reloadViewer.GetEntity());
    if (viewer !is null) g_EntityFuncs.SetOrigin(viewer, viewer.pev.origin + Vector(900, 0, 0));
    SvenVRRelay();
    if (viewer is null || g_glassPoses != 2 || g_visibilityResets != 2)
    {
        g_Game.AlertMessage(at_logged, "SvenVR visibility lab FAIL: leaving range must reset once and discard the expired pose\n");
        return;
    }
    CBasePlayer@ sender = cast<CBasePlayer@>(g_reloadSender.GetEntity());
    if (sender is null || g_Engine.time - g_svenVrSamples[sender.entindex()].received <= g_svenVrVisibleLifetime)
    {
        g_Game.AlertMessage(at_logged, "SvenVR visibility lab FAIL: expected an expired pose before the stop test\n");
        return;
    }
    const int slot = sender.entindex(), sequence = g_svenVrSequence[slot];
    g_ConCommandSystem.ServerCommand(".svenvrlabpose stop");
    g_ConCommandSystem.ServerCommand(".svenvrlabpose 4 3 0 8 -8 24 8 8 26 0 30 30 0 -20 35 -25 50");
    SvenVRRelay();
    if (g_svenVrSequence[slot] != sequence || g_glassPoses != 2 || g_visibilityResets != 2)
    {
        g_Game.AlertMessage(at_logged, "SvenVR visibility lab FAIL: stop after expiry admitted a stale pose or sent another reset\n");
        return;
    }
    g_Game.AlertMessage(at_logged, "SvenVR expired stop lab PASS: queued stale sample discarded without another reset\n");
    g_Game.AlertMessage(at_logged, "SvenVR visibility lab PASS: cover and range exit each reset tracking without a new pose; fresh visible tracking resumed\n");
    g_EngineFuncs.ServerCommand("changelevel svencoop2\n");
}

void SvenVRLabCheckNextMap()
{
    CBasePlayer@ sender = g_PlayerFuncs.FindPlayerByName("SvenVR Lab Replacement");
    CBasePlayer@ viewer = g_PlayerFuncs.FindPlayerByName("SvenVR Lab Viewer");
    // The stock server can drop fake clients on changelevel.
    if (sender is null || !sender.IsConnected()) @sender = g_PlayerFuncs.CreateBot("SvenVR Lab Replacement");
    if (viewer is null || !viewer.IsConnected()) @viewer = g_PlayerFuncs.CreateBot("SvenVR Lab Viewer");
    CBasePlayer@ unseen = g_PlayerFuncs.FindPlayerByName("SvenVR Lab Legacy");
    if (unseen is null || !unseen.IsConnected()) @unseen = g_PlayerFuncs.CreateBot("SvenVR Lab Legacy");
    if (sender is null || viewer is null || unseen is null ||
        !sender.IsConnected() || !viewer.IsConnected() || !unseen.IsConnected())
    {
        g_Game.AlertMessage(at_logged, "SvenVR map transition lab FAIL: next-map bots unavailable\n");
        return;
    }
    const int slot = sender.entindex();
    if (g_svenVrSamples[slot].serial != 0 || g_svenVrSequence[slot] != 0 ||
        g_svenVrLastSample >= 0 || g_svenVrNonce[viewer.entindex()] != 0)
    {
        g_Game.AlertMessage(at_logged, "SvenVR map transition lab FAIL: stale sender state crossed a map boundary\n");
        return;
    }
    g_reloadSender = EHandle(sender);
    g_reloadViewer = EHandle(viewer);
    g_unseenViewer = EHandle(unseen);
    SvenVRSetModelViewer(viewer, 9, 11801);
    SvenVRSetModelViewer(viewer, 8, 11802);
    SvenVRSetModelViewer(unseen, 8, 13000);
    g_PlayerFuncs.RespawnPlayer(sender, true, true);
    g_EntityFuncs.SetOrigin(viewer, sender.pev.origin + Vector(16, 0, 0));
    g_EntityFuncs.SetOrigin(unseen, sender.pev.origin + Vector(2048, 0, 0));
    g_ConCommandSystem.ServerCommand(".svenvrlabpose 4 3 0 8 -8 24 8 8 20 0 30 30 0 -20 35 15 10");
    g_Scheduler.SetTimeout("SvenVRLabCheckNextMapRelay", 0.25f);
}

void SvenVRLabCheckNextMapRelay()
{
    if (g_nextMapNotices != 1 || g_nextMapPoses != 1)
    {
        g_Game.AlertMessage(at_logged, "SvenVR map transition lab FAIL: expected old subscription rejection and one new pose\n");
        return;
    }
    SvenVRLabTrackingStep(1);
}

void SvenVRLabTrackingStep(int step)
{
    if (int(g_nextMapPoses) != step)
    {
        g_Game.AlertMessage(at_logged, "SvenVR map transition lab FAIL: tracking step %1 received %2 poses\n",
            step, g_nextMapPoses);
        return;
    }
    if (step == 4)
    {
        SvenVRLabTeleport();
        return;
    }
    if (step == 1)
        g_ConCommandSystem.ServerCommand(".svenvrlabpose 4 1 0 8 -8 24 0 0 0 0 0 30 0 -20 35 0 0");
    else if (step == 2)
        g_ConCommandSystem.ServerCommand(".svenvrlabpose 4 0 0 0 0 0 0 0 0 0 0 30 0 0 0 0 0");
    else
        g_ConCommandSystem.ServerCommand(".svenvrlabpose 4 3 0 8 -8 24 8 8 26 0 30 30 0 -20 35 -25 50");
    g_Scheduler.SetTimeout("SvenVRLabTrackingStep", 0.25f, step + 1);
}

void SvenVRLabTeleport()
{
    CBasePlayer@ sender = cast<CBasePlayer@>(g_reloadSender.GetEntity());
    if (sender is null || !sender.IsAlive())
    {
        g_Game.AlertMessage(at_logged, "SvenVR map transition lab FAIL: teleport sender unavailable\n");
        return;
    }
    const int slot = sender.entindex();
    Vector origin = sender.pev.origin;
    // A small move must preserve the live stream.
    g_EntityFuncs.SetOrigin(sender, origin + Vector(8, 0, 0));
    SvenVRRelay();
    if (g_teleportResets != 0 || g_svenVrSamples[slot].serial == 0)
    {
        g_Game.AlertMessage(at_logged, "SvenVR map transition lab FAIL: normal movement cleared the stream\n");
        return;
    }
    g_ConCommandSystem.ServerCommand(".svenvrlabpose 4 3 0 8 -8 24 8 8 26 0 30 30 0 -20 35 -25 50");
    if (g_svenVrSequence[slot] != 5)
    {
        g_Game.AlertMessage(at_logged, "SvenVR map transition lab FAIL: no pose queued before teleport\n");
        return;
    }
    g_EntityFuncs.SetOrigin(sender, origin + Vector(0, 0, 512));
    SvenVRRelay();
    if (g_teleportResets != 1 || g_svenVrSamples[slot].serial != 0 ||
        g_svenVrSequence[slot] != 6 || g_nextMapPoses != 4)
    {
        g_Game.AlertMessage(at_logged, "SvenVR map transition lab FAIL: teleport did not discard the queued pose\n");
        return;
    }
    // Return the sender to a known visible location before the next sample.
    g_EntityFuncs.SetOrigin(sender, origin);
    g_ConCommandSystem.ServerCommand(".svenvrlabpose 4 3 0 8 -8 24 8 8 20 0 30 30 0 -20 35 15 10");
    g_Scheduler.SetTimeout("SvenVRLabCheckTeleport", 0.25f);
}

void SvenVRLabCheckTeleport()
{
    CBasePlayer@ sender = cast<CBasePlayer@>(g_reloadSender.GetEntity());
    if (sender is null || g_teleportResets != 1 || g_nextMapPoses != 5)
    {
        g_Game.AlertMessage(at_logged, "SvenVR map transition lab FAIL: expected fresh wrist pose after teleport\n");
        return;
    }
    const int slot = sender.entindex();
    g_ConCommandSystem.ServerCommand(".svenvrlabpose stop extra");
    if (g_teleportResets != 1 || g_svenVrSequence[slot] != 7)
    {
        g_Game.AlertMessage(at_logged, "SvenVR map transition lab FAIL: malformed stop cleared the pose\n");
        return;
    }
    g_ConCommandSystem.ServerCommand(".svenvrlabpose stop");
    g_ConCommandSystem.ServerCommand(".svenvrlabpose stop");
    g_ConCommandSystem.ServerCommand(".svenvrlabpose 4 3 0 8 -8 24 8 8 26 0 30 30 0 -20 35 -25 50");
    if (g_teleportResets != 2 || g_svenVrSamples[slot].serial != 0 || g_svenVrSequence[slot] != 8)
    {
        g_Game.AlertMessage(at_logged, "SvenVR map transition lab FAIL: stop repeated or bypassed pose timing\n");
        return;
    }
    g_Scheduler.SetTimeout("SvenVRLabResumePose", 0.15f);
}

void SvenVRLabResumePose()
{
    // Match the client's delayed stop retry before submitting a new pose.
    g_ConCommandSystem.ServerCommand(".svenvrlabpose stop");
    if (g_teleportResets != 2)
    {
        g_Game.AlertMessage(at_logged, "SvenVR map transition lab FAIL: delayed stop duplicated the reset\n");
        return;
    }
    g_ConCommandSystem.ServerCommand(".svenvrlabpose 4 3 0 8 -8 24 8 8 26 0 30 30 0 -20 35 -25 50");
    g_Scheduler.SetTimeout("SvenVRLabCheckResumePose", 0.25f);
}

void SvenVRLabCheckResumePose()
{
    if (g_teleportResets != 2 || g_nextMapPoses != 6)
    {
        g_Game.AlertMessage(at_logged, "SvenVR map transition lab FAIL: expected fresh wrist pose after suspension\n");
        return;
    }
    CBasePlayer@ sender = cast<CBasePlayer@>(g_reloadSender.GetEntity());
    CBasePlayer@ unseen = cast<CBasePlayer@>(g_unseenViewer.GetEntity());
    if (sender is null || unseen is null || !unseen.IsConnected() ||
        g_svenVrViewers[unseen.entindex()].GetEntity() !is unseen ||
        g_svenVrLifecycle[unseen.entindex() * g_svenVrViewers.length() + sender.entindex()] != 0)
    {
        g_Game.AlertMessage(at_logged, "SvenVR lifecycle lab FAIL: unseen viewer was not subscribed or recorded a delivery\n");
        return;
    }
    SvenVRDisconnect(sender);
    if (g_unseenNotices != 0 || g_nextMapRetire != 1)
    {
        g_Game.AlertMessage(at_logged, "SvenVR lifecycle lab FAIL: reset or retirement reached the wrong audience\n");
        return;
    }
    g_Game.AlertMessage(at_logged, "SvenVR lifecycle lab PASS: only a viewer that received poses got lifecycle messages\n");
    g_Game.AlertMessage(at_logged, "SvenVR map transition lab PASS: tracking recovered after teleport and pose suspension\n");
}

void SvenVRLabCaptureReload(CBasePlayer@ recipient, const string& in payload, bool reliable)
{
    if (recipient is g_unseenViewer.GetEntity())
    {
        if (payload.Find("SVIZ 13000 ") == 0 || payload.Find("SVIR 13000 ") == 0)
            ++g_unseenNotices;
        return;
    }
    CBasePlayer@ viewer = cast<CBasePlayer@>(g_reloadViewer.GetEntity());
    if (viewer is null || recipient !is viewer)
        return;
    if (reliable && payload == "SVIS 11800")
        ++g_reloadNotices;
    else if (reliable && payload == "SVIS 11801" && g_Engine.mapname == "svencoop2")
        ++g_nextMapNotices;
    else if (payload.Find("SVIK5 11802 ") == 0 && g_Engine.mapname == "svencoop2")
        ++g_nextMapPoses;
    else if (reliable && payload.Find("SVIZ 11802 ") == 0 && g_Engine.mapname == "svencoop2")
        ++g_teleportResets;
    else if (reliable && payload.Find("SVIR 11802 ") == 0 && g_Engine.mapname == "svencoop2")
    {
        ++g_nextMapRetire;
        return;
    }
    else if (reliable && payload == "SVIR 11801 " + g_retiredSlot + " " + g_retiredGeneration)
        ++g_retireNotices;
    else if (reliable && g_testingVisibility && payload.Find("SVIZ 11801 ") == 0)
    {
        ++g_visibilityResets;
        g_Game.AlertMessage(at_logged, "SvenVR test TextMsg: %1\n", payload);
        return;
    }
    else if (payload.Find("SVIK5 11801 ") == 0)
    {
        if (g_testingVisibility) ++g_glassPoses;
        else ++g_reloadPoses;
    }
    else return;
    g_Game.AlertMessage(at_logged, "SvenVR test TextMsg: %1\n", payload);
}
