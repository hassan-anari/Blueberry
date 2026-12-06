/* Engine adapters: translate a VALIDATED Blueberry scene into engine-specific scripts.
 * Only numbers from the validated scene and sanitised identifiers reach the scripts; no free text,
 * no file paths from the scene, no engine code supplied by a provider. */
#ifndef BB3D_ADAPTERS_H
#define BB3D_ADAPTERS_H
#include "bb3d_scene.h"

/* Forma-Pipe (geometry): room, furniture, equipment and actors as blocking proxies built from Forma primitives.
 * Returns malloc'd script text. */
char *bb3d_emit_forma(const bb3d_scene *s, int shot);
/* Jolteon-Pipe (render): imports a GLB and reproduces the shot camera and lights. glb_name must be a bare file name. */
char *bb3d_emit_jolteon(const bb3d_scene *s, int shot, const char *glb_name, int width, int height);
/* BoneDry-Pipe (motion): procedural biped walk for an actor's blocking path. */
char *bb3d_emit_bonedry(const bb3d_scene *s, int actor, float duration_s);
/* Sanitised engine identifier for an entity id ("p_" + [a-z0-9_]) */
void bb3d_engine_ident(const char *id, char *out, int cap);
#endif
