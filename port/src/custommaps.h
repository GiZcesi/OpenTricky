/* custommaps -- custom maps (Slopesmith exports converted for the Xbox) on
 * the Select Venue screen (see custommaps.c).
 *
 * A map package is a folder mods\maps\<folder>\ beside the executable:
 *   custom.big        the course, converted with the stem "custom"
 *   Slopesmith.json   title, author, description, version, preview, mode
 *   preview.png       optional picture for the venue screen (not used yet)
 *
 * On Select Venue, R3 (or its keyboard key) opens the map selector on the
 * venue in view; the chosen map then takes that venue's place for the race
 * (its camera, music and loading screen stay the venue's). Nothing on the
 * disc changes: the course list entry of that venue points at the package
 * for that race only. No package: nothing is hooked. */
#ifndef CUSTOMMAPS_H
#define CUSTOMMAPS_H

/* Finds the packages in <exe dir>\mods\maps. Call once, before the title
 * starts (the hooks are handed out or not from what it finds). */
void custommaps_init(void);

/* recomp_lookup_manual: the Select Venue hooks (only with a package). */
void (*custommaps_lookup(unsigned int xbox_va))(void);

#endif
