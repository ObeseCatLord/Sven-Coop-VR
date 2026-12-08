const bool SvenVRTestSeparateLadder = false;

void PluginInit()
{
    g_Module.ScriptInfo.SetAuthor("SvenVR test");
    g_Module.ScriptInfo.SetContactInfo("https://github.com/ObeseCatLord/Sven-Coop-VR");
}

void MapInit()
{
    g_Scheduler.SetTimeout("TestLadder", 1.0f);
}

Vector LadderTrial(CBasePlayer@ bot, float pitch, float yaw, float up, uint16 buttons, bool& out onLadder)
{
    // Start on the open side of brush *30 in svencoop2, clear of both ends.
    Vector start(2328, -2304, -190);
    g_EntityFuncs.SetOrigin(bot, start);
    bot.pev.velocity = g_vecZero;
    bot.pev.basevelocity = g_vecZero;
    bot.pev.movetype = MOVETYPE_WALK;
    g_EngineFuncs.RunPlayerMove(bot.edict(), Vector(pitch, yaw, 0), 120, 0, up, buttons, 0, 50);
    onLadder = bot.pev.movetype == MOVETYPE_FLY;
    return bot.pev.origin - start;
}

void TestLadder()
{
    CBasePlayer@ bot = g_PlayerFuncs.CreateBot("SvenVR ladder probe");
    if (bot is null)
    {
        g_Game.AlertMessage(at_logged, "SvenVR ladder FAIL: could not create bot\n");
        return;
    }
    if (!bot.IsAlive()) g_PlayerFuncs.RespawnPlayer(bot, true, true);
    bool firstAttached, oppositeAttached, pitchedAttached, analogAttached;
    Vector first = LadderTrial(bot, 0, 0, 0, IN_FORWARD, firstAttached);
    Vector opposite = LadderTrial(bot, 0, 180, 0, IN_FORWARD, oppositeAttached);
    Vector pitched = LadderTrial(bot, 45, 0, 0, IN_FORWARD, pitchedAttached);
    Vector analog = LadderTrial(bot, 0, 0, 160, 0, analogAttached);
    g_Game.AlertMessage(at_logged, "SvenVR ladder displacement: forward %1, opposite %2, pitched %3, analog %4\n",
        first.ToString(), opposite.ToString(), pitched.ToString(), analog.ToString());
    float expected = SvenVRTestSeparateLadder ? opposite.z : -opposite.z;
    if (!firstAttached || !oppositeAttached || !pitchedAttached || !analogAttached ||
        opposite.z <= 1.0f || abs(first.z - expected) > 0.05f ||
        pitched.z >= -opposite.z - 1.0f || analog.Length() > 0.05f)
    {
        g_Game.AlertMessage(at_logged, "SvenVR ladder FAIL: stock movement contract changed\n");
        return;
    }
    g_Game.AlertMessage(at_logged, "SvenVR ladder PASS: expected steering and direction buttons drove climbing\n");
}
