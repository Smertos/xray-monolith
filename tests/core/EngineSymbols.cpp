#include "stdafx.h"

#include "../../src/xrGame/Actor_Flags.h"

// xrCore refers to these symbols of the engine executable and of the game.
enum Console_mark : int;
Flags32 psActorFlags = {};
XRCORE_API u32 build_id = 0;
XRCORE_API LPCSTR build_date = "";
bool is_console_mark(Console_mark) { return false; }
xr_string get_modded_exes_version_string() { return "0"; }
// xrParticles and headers of the engine refer to these.
float ps_particle_update_coeff = 1.f;
class CSound_manager_interface;
CSound_manager_interface* Sound = nullptr;
LPCSTR get_modded_exes_name() { return "xrCore tests"; }
