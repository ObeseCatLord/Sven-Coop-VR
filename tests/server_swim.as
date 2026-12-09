
void PluginInit()
{
    g_Module.ScriptInfo.SetAuthor("SvenVR test");
    g_Module.ScriptInfo.SetContactInfo("https://github.com/ObeseCatLord/Sven-Coop-VR");
}

void MapInit()
{
    g_Scheduler.SetTimeout("TestSwim", 1.0f);
}

Vector SwimTrial(CBasePlayer@ bot, uint trial, bool& out submerged)
{
    // Start underwater, near the middle of brush *33 in svencoop2.
    Vector start(1008, -2296, -210);
    g_EntityFuncs.SetOrigin(bot, start);
    bot.pev.velocity = g_vecZero;
    bot.pev.basevelocity = g_vecZero;
    bot.pev.movetype = MOVETYPE_WALK;
    RunSwimCommand(bot, trial);
    submerged = bot.pev.waterlevel == WATERLEVEL_HEAD;
    return bot.pev.velocity;
}

void TestSwim()
{
    CBasePlayer@ bot = g_PlayerFuncs.CreateBot("SvenVR swim probe");
    if (bot is null)
    {
        g_Game.AlertMessage(at_logged, "SvenVR swim FAIL: could not create bot\n");
        return;
    }
    if (!bot.IsAlive()) g_PlayerFuncs.RespawnPlayer(bot, true, true);
    bool firstSubmerged, secondSubmerged, lowerSubmerged, duckSubmerged;
    Vector aimDown = SwimTrial(bot, 0, firstSubmerged);
    Vector aimUp = SwimTrial(bot, 1, secondSubmerged);
    Vector lookDown = SwimTrial(bot, 2, lowerSubmerged);
    Vector duck = SwimTrial(bot, 3, duckSubmerged);
    g_Game.AlertMessage(at_logged, "SvenVR swim velocity: aim down %1, aim up %2, look down %3, crouch %4\n",
        aimDown.ToString(), aimUp.ToString(), lookDown.ToString(), duck.ToString());
    // Sven clamps the combined command inputs before applying water physics.
    // Opposite weapon pitches can reach that cap at different speeds.
    Vector rising(0.8660254f, 0, 0.5f);
    Vector descending(0.8660254f, 0, -0.5f);
    if (!firstSubmerged || !secondSubmerged || !lowerSubmerged || !duckSubmerged ||
        aimDown.Length() < 1.0f || aimUp.Length() < 1.0f || lookDown.Length() < 1.0f ||
        (aimDown.Normalize() - rising).Length() > 0.01f ||
        (aimUp.Normalize() - rising).Length() > 0.01f ||
        (lookDown.Normalize() - descending).Length() > 0.01f ||
        duck.x <= 1.0f || duck.z >= -1.0f)
    {
        g_Game.AlertMessage(at_logged, "SvenVR swim FAIL: expected submerged forward and vertical movement\n");
        return;
    }
    g_Game.AlertMessage(at_logged, "SvenVR swim PASS: the headset steered swimming independently of aim, and crouch descended\n");
}
