module;
#include "xrModules.h"
export module xr.game.main60;
import std.compat;
export import xr.engine15;
export import xr.engine2;
export import xr.game.base13;
import xr.core;
export extern "C++"
{
#include "xrGame/filetransfer_common.h"
#include "xrGame/filetransfer_node.h"
#include "xrGame/filereceiver_node.h"
#include "xrGame/file_transfer.h"
#include "xrGame/screenshot_server.h"
#include "xrGame/screenshot_manager.h"
}
