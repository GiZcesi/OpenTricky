/*
 * pad_route.h -- how the game reads a controller: through XInput, or itself
 * through SDL (pad_sdl.c). Shared by the game and the launcher, so that both
 * answer the same for the same controller. No SDL here.
 *
 * XInput first: whatever Windows gives as an Xbox controller is read through
 * XInput, and only there. SDL is for the controllers XInput does not give: a
 * Steam Controller, a DualShock 4, a DualSense, a Switch Pro controller, a
 * DirectInput gamepad SDL has a mapping for ...
 *
 * A tool can stand between the two: Steam Input, DS4Windows and the like read
 * a controller and plug in a virtual Xbox one in its place. The game would
 * then see the same controller twice, as two players. While such a virtual
 * controller is there, the tool has the last word: the game reads XInput only.
 */
#ifndef SSX_PAD_ROUTE_H
#define SSX_PAD_ROUTE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Is this device, seen by SDL, one that XInput gives? path: the device path
 * SDL has for it (NULL: none); xbox_type: SDL says Xbox 360 or Xbox One. */
int pad_route_xinput(const char *path, unsigned vendor, unsigned product, int xbox_type);

/* A virtual Xbox controller is plugged in by a tool: NULL if none, else whose
 * ("Steam Input", "a virtual Xbox controller"). Asks Windows each time (well
 * under a millisecond): not for the game's own threads. */
const char *pad_route_tool(void);

/* The parent of a virtual controller, by its device instance id, is a bus
 * made by software ("ROOT\..."), never a USB hub or a radio. */
int pad_route_software_bus(const wchar_t *parent_id);

#ifdef __cplusplus
}
#endif

#endif /* SSX_PAD_ROUTE_H */
