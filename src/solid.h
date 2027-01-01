/* Invisible solid boxes in the game's world: floors, walls, ramps and steps that stop the player. Each is a unit with a game
 * unit's collision, stretched to the box that is wanted. Needs nothing but HellForge's mod SDK, so any mod can carry it. All
 * calls are made on the game thread. */
#ifndef SOLID_H
#define SOLID_H
#include <stdint.h>
#include "hellforge_mod.h"

/* The game's own shape at scale 1, measured in its file: half its size along x, y and z, and where its middle is from the unit's
 * place. */
#define SOLID_SHAPE_X 9.97805f
#define SOLID_SHAPE_Y 7.98494f
#define SOLID_SHAPE_Z 1.015f
#define SOLID_SHAPE_MIDDLE 0.0f, 0.0f, 0.0f

typedef struct SolidBox
{
    float middle[3]; /* metres, in the world; z is up */
    float half[3];   /* half the length (along x before it is turned), width (y) and height (z), metres, all above 0 */
    float yaw;       /* degrees about z, counterclockwise seen from above */
    float pitch;     /* degrees: the end of the length that x points at goes up; done before the yaw */
} SolidBox;

typedef enum SolidState { SOLID_FAILED, SOLID_LOADING, SOLID_READY } SolidState;

/* Asks for the package the collider unit is in, and says whether boxes can be put up now. Call it again while it says
 * SOLID_LOADING. */
SolidState SolidLoad(HfMod* mod, const char* package, const char* unit);

/* The pose of the collider unit for a box: 16 floats, rows, the x, y and z axes and then the place. */
void SolidPose(const SolidBox* box, float pose[16]);

/* The engine's main world now, or NULL. */
void* SolidWorld(HfMod* mod);

/* Puts a box up in the main world. The unit's handle, or 0: it is not there. */
uint32_t SolidPut(HfMod* mod, const char* unit, const SolidBox* box);

/* Takes units away that were put into `world`, and sets every handle in the list to 0, so that none is ever taken twice. Units
 * that are gone already, and all of them when the main world is another one now, are only forgotten. How many were taken. */
int SolidTake(HfMod* mod, void* world, uint32_t* units, int count);
#endif
