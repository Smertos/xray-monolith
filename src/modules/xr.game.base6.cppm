module;
#include "xrModules.h"
export module xr.game.base6;
import std.compat;
export import xr.core;
export import xr.engine2;
export import xr.engine24;
export import xr.engine8;
export import xr.game.base11;
export import xr.game.base3;
export import xr.game.base7;
export import xr.xmlparser;
export extern "C++"
{
#include "xrServerEntities/shared_data.h"
#include "xrServerEntities/xml_str_id_loader.h"
#include "xrGame/PhraseDialogDefs.h"
#include "xrGame/PhraseScript.h"
#include "xrGame/Phrase.h"
#include "xrGame/PhraseDialog.h"
#include "xrGame/PhraseDialogManager.h"
#include "xrGame/HUDCrosshair.h"
#include "xrGame/AI_PhraseDialogManager.h"
}
