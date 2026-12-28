module;
#include "xrModules.h"
export module xr.engine3;
import std.compat;
export import xr.cdb;
export import xr.core;
export import xr.engine2;
export import xr.game.base;
export import xr.game.base2;
export import xr.game.base4;
export import xr.game.base9;
export extern "C++"
{
#include "xrServerEntities/xrServer_Objects_Abstract.h"
#include "xrServerEntities/ShapeData.h"
#include "xrServerEntities/WaveForm.h"
#include "xrServerEntities/PropertiesListTypes.h"
#include "xrCore/ChooseTypes.H"
#include "xrServerEntities/ItemListTypes.h"
#include "xrServerEntities/xrEProps.h"
#include "Include/xrRender/DrawUtils.h"
#include "xrServerEntities/script_value_container.h"
#include "xrServerEntities/xrServer_Object_Base.h"
#include "Include/xrRender/DebugShader.h"
}
