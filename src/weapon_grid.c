#include "weapon_grid.h"
#include "menu_keyboard.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

enum { HeaderHeight = 32, CellWidth = VrGridWidth / VrGridColumns,
    CellHeight = (VrGridHeight - HeaderHeight) / VrGridRows };

static XrQuaternionf multiply(XrQuaternionf a, XrQuaternionf b)
{
    return (XrQuaternionf){a.w*b.x + a.x*b.w + a.y*b.z - a.z*b.y,
        a.w*b.y - a.x*b.z + a.y*b.w + a.z*b.x,
        a.w*b.z + a.x*b.y - a.y*b.x + a.z*b.w,
        a.w*b.w - a.x*b.x - a.y*b.y - a.z*b.z};
}

XrPosef vr_weapon_grid_mount(const VrHand *support, unsigned support_hand)
{
    /* Lambda1VR-PC mounts the selector along the support hand's aim, measured from its palm. */
    const float half_yaw = support_hand == 0 ? .34906585f : -.34906585f;
    const float half_pitch = -.17453293f;
    XrQuaternionf aim = support->aim.orientation;
    XrQuaternionf turn = {.y = sinf(half_yaw), .w = cosf(half_yaw)};
    XrQuaternionf tilt = {.x = sinf(half_pitch), .w = cosf(half_pitch)};
    XrVector3f offset = vr_tracking_rotate(aim, (XrVector3f){0, .035f, -.35f});
    XrVector3f palm = support->grip.position;
    return (XrPosef){.orientation = multiply(aim, multiply(turn, tilt)),
        .position = {palm.x + offset.x, palm.y + offset.y, palm.z + offset.z}};
}

VrPanelHit vr_weapon_grid_ray(XrPosef pose, XrPosef aim)
{
    XrQuaternionf q = pose.orientation;
    XrQuaternionf inverse = {-q.x, -q.y, -q.z, q.w};
    XrVector3f offset = {aim.position.x-pose.position.x, aim.position.y-pose.position.y,
        aim.position.z-pose.position.z};
    XrVector3f origin = vr_tracking_rotate(inverse, offset);
    XrVector3f ray = vr_tracking_rotate(inverse, vr_tracking_rotate(aim.orientation, (XrVector3f){0, 0, -1}));
    return vr_panel_hit((VrPanelLayout){.width = VR_GRID_WIDTH_METRES, .height = VR_GRID_HEIGHT_METRES},
        (float[3]){origin.x, origin.y, origin.z}, (float[3]){ray.x, ray.y, ray.z});
}

static unsigned grid_hit(const VrWeaponGrid *grid, VrPanelHit hit)
{
    if (!hit.inside || !(hit.u >= 0 && hit.u < 1 && hit.v >= 0 && hit.v < 1)) return 0;
    unsigned x = (unsigned)(hit.u * VrGridWidth), y = (unsigned)(hit.v * VrGridHeight);
    if (y < HeaderHeight) return 0;
    unsigned index = grid->page * VrGridPageSize + (y - HeaderHeight) / CellHeight * VrGridColumns + x / CellWidth;
    return index < grid->count ? index + 1 : 0;
}

const VrWeaponEntry *vr_weapon_grid_step(VrWeaponGrid *grid, const void *slots, bool available,
    bool button, float grip, float page_axis, VrPanelHit hit, unsigned active_weapon)
{
    if (!available || !isfinite(grip)) {
        grid->open = grid->armed = false;
        grid->presented = 0;
        return NULL;
    }
    bool opening = !grid->open && grid->armed && button && grip > .75f;
    grid->armed = !button;
    if (opening) {
        grid->count = vr_weapon_inventory_snapshot(slots, grid->items);
        grid->open = grid->count != 0;
        grid->page = grid->presented = grid->hover = 0;
        grid->page_ready = false;
        grid->active_weapon = active_weapon;
        ++grid->revision;
    }
    if (!grid->open) return NULL;
    if (!button || grip <= .55f) {
        unsigned selected = grid->presented;
        grid->open = false;
        grid->presented = 0;
        if (!button && grip > .55f && selected && selected == grid_hit(grid, hit)) return &grid->items[selected - 1];
        return NULL;
    }

    unsigned previous_page = grid->page;
    if (isfinite(page_axis) && fabsf(page_axis) < .35f) grid->page_ready = true;
    if (grid->page_ready && fabsf(page_axis) > .7f) {
        if (page_axis > 0 && grid->page) --grid->page;
        if (page_axis < 0 && (grid->page + 1) * VrGridPageSize < grid->count) ++grid->page;
        grid->page_ready = false;
    }
    unsigned hover = grid_hit(grid, hit);
    if (grid->hover != hover || grid->page != previous_page) {
        grid->hover = hover;
        ++grid->revision;
    }
    return NULL;
}

void vr_weapon_grid_presented(VrWeaponGrid *grid, bool submitted)
{
    grid->presented = grid->open && submitted ? grid->hover : 0;
}

void vr_weapon_grid_pixels(uint8_t *pixels, const VrWeaponGrid *grid)
{
    const uint8_t bg[] = {17, 25, 33, 255}, card[] = {37, 50, 61, 255};
    const uint8_t current[] = {52, 76, 73, 255}, hovered[] = {38, 104, 139, 255};
    const uint8_t text[] = {242, 249, 251, 255};
    vr_panel_pixels_rect(pixels, VrGridWidth, 0, 0, VrGridWidth, VrGridHeight, bg);
    char heading[40];
    unsigned pages = (grid->count + VrGridPageSize - 1) / VrGridPageSize;
    if (pages > 1) snprintf(heading, sizeof(heading), "Weapons  %u / %u", grid->page + 1, pages);
    else strcpy(heading, "Weapons");
    vr_panel_pixels_label(pixels, VrGridWidth, 0, 0, VrGridWidth, HeaderHeight, heading, text);

    unsigned first = grid->page * VrGridPageSize;
    for (unsigned cell = 0; cell < VrGridPageSize && first + cell < grid->count; ++cell) {
        const VrWeaponEntry *weapon = &grid->items[first + cell];
        unsigned x = cell % VrGridColumns * CellWidth, y = HeaderHeight + cell / VrGridColumns * CellHeight;
        const uint8_t *color = grid->hover == first + cell + 1 ? hovered : weapon->id == grid->active_weapon ? current : card;
        vr_panel_pixels_rect(pixels, VrGridWidth, x+3, y+3, CellWidth-6, CellHeight-6, color);
        char label[30];
        const char *name = weapon->name + 7;
        size_t length = strlen(name);
        if (length >= sizeof(label)) snprintf(label, sizeof(label), "%.26s...", name);
        else memcpy(label, name, length + 1);
        for (char *character = label; *character; ++character)
            if (*character == '_') *character = ' ';
        vr_panel_pixels_label(pixels, VrGridWidth, x+3, y+3, CellWidth-6, CellHeight-6, label, text);
    }

    /* Upload rows in OpenGL order. The capture path flips for Vulkan and D3D11. */
    uint8_t row[VrGridWidth * 4];
    for (unsigned i = 0; i < VrGridHeight / 2; ++i) {
        uint8_t *top = pixels + i * sizeof(row), *bottom = pixels + (VrGridHeight - i - 1) * sizeof(row);
        memcpy(row, top, sizeof(row));
        memcpy(top, bottom, sizeof(row));
        memcpy(bottom, row, sizeof(row));
    }
}
