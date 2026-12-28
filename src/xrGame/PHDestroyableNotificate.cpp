#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
import std.compat;
import xr.core;
import xr.engine3;
import xr.engine5;
import xr.game.base16;
import xr.game.base17;
import xr.game.base2;
import xr.game.base22;
import xr.game.base25;
import xr.game.base3;
import xr.game.base32;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "PHDestroyableNotificate.h"
#include "alife_space.h"
#include "Hit.h"
#include "PHDestroyable.h"
#include "Level.h"
#include "xrServer_Object_Base.h"
#include "../xrEngine/xr_object.h"
#include "PhysicsShellHolder.h"
#include "xrServer_Objects.h"
#endif

void CPHDestroyableNotificate::spawn_notificate(CSE_Abstract* so)
{
	CPHDestroyableNotificator* D = NULL;
	CSE_PHSkeleton* po = smart_cast<CSE_PHSkeleton*>(so);
	u16 id = u16(-1);
	if (po)
		id = po->get_source_id();
	if (id != u16(-1))
		D = smart_cast<CPHDestroyableNotificator*>(Level().Objects.net_Find(id));
	if (D)
		D->NotificateDestroy(this);
	po->source_id = BI_NONE;
}
