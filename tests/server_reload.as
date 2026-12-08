// Append after the ordered/impairment fixture completes, then reload this module.
EHandle g_reloadViewer;
uint g_reloadNotices = 0, g_reloadPoses = 0;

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
    g_reloadViewer = EHandle(viewer);
    SvenVRSetModelViewer(viewer, 9, 11800);
    if (g_reloadNotices != 1 || g_svenVrRelayTimer is null)
    {
        g_Game.AlertMessage(at_logged, "SvenVR live reload lab FAIL: missing old subscription response or timer\n");
        return;
    }

    SvenVRSetModelViewer(viewer, 8, 11900);
    SvenVRSetModelViewer(viewer, 9, 11900);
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

    uint slot = sender.entindex();
    // Model the same sender's first sample in the replacement module.
    g_svenVrGeneration[slot] = 7;
    g_svenVrSequence[slot] = 1;
    SvenVRPoseSample@ sample = g_svenVrSamples[slot];
    sample.sender = EHandle(sender);
    sample.serial = ++g_svenVrSerial;
    sample.received = g_svenVrLastSample = g_Engine.time;
    sample.mask = 3;
    sample.left = Vector(8, -8, 24);
    sample.right = Vector(8, 8, 26);
    sample.rightTwist = 30;
    sample.rightPitch = -25;
    sample.rightYaw = 50;
    sample.pitch = 30;
    sample.fullHead = true;
    sample.wrists = true;
    g_Scheduler.SetTimeout("SvenVRLabCheckReloaded", 0.5f);
}

void SvenVRLabCheckReloaded()
{
    if (g_reloadPoses == 1)
        g_Game.AlertMessage(at_logged, "SvenVR live reload lab PASS: first full wrist pose relayed to the original viewer\n");
    else
        g_Game.AlertMessage(at_logged, "SvenVR live reload lab FAIL: expected one relayed pose after reload\n");
}

void SvenVRLabCaptureReload(CBasePlayer@ recipient, const string& in payload)
{
    CBasePlayer@ viewer = cast<CBasePlayer@>(g_reloadViewer.GetEntity());
    if (viewer is null || recipient !is viewer)
        return;
    if (payload == "SVIS 11800")
        ++g_reloadNotices;
    else if (payload.Find("SVIK5 11900 ") == 0)
        ++g_reloadPoses;
    else return;
    g_Game.AlertMessage(at_logged, "SvenVR test TextMsg: %1\n", payload);
}
