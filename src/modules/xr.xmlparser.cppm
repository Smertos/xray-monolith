module;
#include "xrModules.h"
#include <ctype.h>
export module xr.xmlparser;
import std.compat;
import xr.core;
export extern "C++"
{
#include "xrXMLParser/xrXMLParser.h"
#include "xrXMLParser/tinyxml.h"
#include "xrGame/ui/xrUIXmlParser.h"
}
