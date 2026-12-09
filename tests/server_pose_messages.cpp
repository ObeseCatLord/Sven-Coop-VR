#include <cstdio>
#include <cstring>
#include "extdll.h"
#include "meta_api.h"
#include "h_export.h"

namespace {
enginefuncs_t engine;
meta_globals_t *meta;
int text_message_id;

struct TextMessage {
    int destination, recipient;
    unsigned writes;
    unsigned char prefix;
    char payload[127];
    bool active, captured, invalid;
};
TextMessage message;

int registered_message(const char *name, int)
{
    if (name && std::strcmp(name, "TextMsg") == 0)
        text_message_id = *static_cast<int *>(meta->orig_ret);
    meta->mres = MRES_IGNORED;
    return 0;
}

void begin_message(int destination, int type, const float *, edict_t *recipient)
{
    message = {};
    message.active = text_message_id && type == text_message_id;
    if (message.active) {
        message.destination = destination;
        message.recipient = recipient ? engine.pfnIndexOfEdict(recipient) : 0;
    }
    meta->mres = MRES_IGNORED;
}

void write_byte(int value)
{
    if (message.active) {
        if (message.writes++ != 0) message.invalid = true;
        message.prefix = static_cast<unsigned char>(value);
    }
    meta->mres = MRES_IGNORED;
}

void write_string(const char *value)
{
    if (message.active) {
        if (message.writes++ != 1) message.invalid = true;
        if (value && (!std::strncmp(value, "SVIB ", 5) || !std::strncmp(value, "SVIZ ", 5) ||
            !std::strncmp(value, "SVIA ", 5) || !std::strncmp(value, "SVCP", 4))) {
            message.captured = true;
            size_t bytes = std::strlen(value) + 1;
            if (bytes <= sizeof(message.payload)) std::memcpy(message.payload, value, bytes);
            else message.invalid = true;
        }
    }
    meta->mres = MRES_IGNORED;
}

void write_other_int(int)
{
    if (message.active) message.invalid = true;
    meta->mres = MRES_IGNORED;
}

void write_other_float(float)
{
    write_other_int(0);
}

void end_message()
{
    if (message.active && message.captured) {
        if (message.invalid || message.writes != 2) {
            engine.pfnAlertMessage(at_logged, "SvenVR engine TextMsg FAIL: expected one byte and one string\n");
        } else {
            char hex[2 * (sizeof(message.payload) + 1) + 1];
            std::snprintf(hex, 3, "%02x", unsigned(message.prefix));
            size_t length = std::strlen(message.payload) + 1;
            for (size_t i = 0; i < length; ++i)
                std::snprintf(hex + 2 * (i + 1), 3, "%02x", unsigned(static_cast<unsigned char>(message.payload[i])));
            engine.pfnAlertMessage(at_logged, "SvenVR engine TextMsg: %d %d %s\n",
                message.recipient, message.destination, hex);
        }
    }
    message = {};
    meta->mres = MRES_IGNORED;
}

int engine_post(enginefuncs_t *hooks, int *version)
{
    if (*version != ENGINE_INTERFACE_VERSION) {
        *version = ENGINE_INTERFACE_VERSION;
        return 0;
    }
    *hooks = {};
    hooks->pfnRegUserMsg = registered_message;
    hooks->pfnMessageBegin = begin_message;
    hooks->pfnWriteByte = write_byte;
    hooks->pfnWriteString = write_string;
    hooks->pfnWriteChar = write_other_int;
    hooks->pfnWriteShort = write_other_int;
    hooks->pfnWriteLong = write_other_int;
    hooks->pfnWriteEntity = write_other_int;
    hooks->pfnWriteAngle = write_other_float;
    hooks->pfnWriteCoord = write_other_float;
    hooks->pfnMessageEnd = end_message;
    return 1;
}

plugin_info_t info{META_INTERFACE_VERSION, "SvenVR pose message fixture", "1", __DATE__,
    "Sven Co-op VR", "https://github.com/ObeseCatLord/Sven-Coop-VR", "SVENVRTEST", PT_STARTUP, PT_ANYTIME};
}

void WINAPI GiveFnptrsToDll(enginefuncs_t *source, globalvars_t *)
{
    engine = *source;
}

int Meta_Query(const char *version, plugin_info_t **plugin, mutil_funcs_t *)
{
    *plugin = &info;
    return std::strcmp(version, META_INTERFACE_VERSION) == 0;
}

int Meta_Attach(PLUG_LOADTIME, META_FUNCTIONS *callbacks, meta_globals_t *state, gamedll_funcs_t *)
{
    meta = state;
    *callbacks = {};
    callbacks->pfnGetEngineFunctions_Post = engine_post;
    return 1;
}

int Meta_Detach(PLUG_LOADTIME, PL_UNLOAD_REASON) { return 1; }
