////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_storage_manager.cpp
//	Created 	: 25.12.2002
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife Simulator storage manager
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.engine;
import xr.engine13;
import xr.game.base16;
import xr.game.base19;
import xr.game.base21;
import xr.game.base22;
import xr.game.base40;
import xr.game.common;
import xr.game.main.leaf9;
import xr.game.main40;
import xr.game.main45;
import xr.game.main47;
import xr.game.main48;
import xr.game.main49;
import xr.game.main72;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "alife_storage_manager.h"
#include "alife_simulator_header.h"
#include "alife_time_manager.h"
#include "alife_spawn_registry.h"
#include "alife_object_registry.h"
#include "alife_graph_registry.h"
#include "alife_group_registry.h"
#include "alife_registry_container.h"
#include "xrServer.h"
#include "Level.h"
#include "../xrEngine/x_ray.h"
#include "saved_game_wrapper.h"
#include "string_table.h"
#include "../xrEngine/IGame_Persistent.h"
#include "autosave_manager.h"
#endif
//Alundaio
#ifdef ENGINE_LUA_ALIFE_STORAGE_MANAGER_CALLBACKS
#ifndef XR_MODULES
#include "pch_script.h"
#include "../../xrServerEntities/script_engine.h"
#endif
#endif
//-Alundaio

extern XRCORE_API string_path g_bug_report_file;

using namespace ALife;
#ifdef ENGINE_LUA_ALIFE_STORAGE_MANAGER_CALLBACKS
 //Alundaio
#endif

extern string_path g_last_saved_game;

CALifeStorageManager::~CALifeStorageManager()
{
	*g_last_saved_game = 0;
}

bool CALifeStorageManager::set_save_name(LPCSTR save_name)
{
	if (!save_name || !*save_name)
	{
		if (*m_save_name)
			return (true);
		Msg("! There is no file name specified!");
		return (false);
	}

	const size_t length = strlen(FS.get_path("$game_saves$")->m_Path) + strlen(save_name) +
		strlen(CSavedScriptData::longest_extension());
	if (length >= sizeof(string_path))
	{
		Msg("! The name of the saved game is too long: %s", save_name);
		return (false);
	}
	strconcat(sizeof(m_save_name), m_save_name, save_name, SAVE_EXTENSION);
	return (true);
}

bool CALifeStorageManager::write_save(LPCSTR file_name)
{
	CSavedScriptData script_data(m_save_name);
	if (!script_data.protect())
		return (false);

	//Alundaio: To get the savegame fname to make our own custom save states
#ifdef ENGINE_LUA_ALIFE_STORAGE_MANAGER_CALLBACKS
	::luabind::functor<void> funct1;
	if (ai().script_engine().functor("alife_storage_manager.CALifeStorageManager_before_save", funct1))
		funct1((LPCSTR)m_save_name);
#endif
	//-Alundaio

	xr_vector<u8> file;
	{
		CMemoryWriter stream;
		header().save(stream);
		time_manager().save(stream);
		spawns().save(stream);
		objects().save(stream);
		registry().save(stream);

		const u32 file_header[] = {u32(-1), ALIFE_VERSION, stream.tell()};
		file.resize(sizeof(file_header) + rtc_csize(stream.tell()));
		CopyMemory(file.data(), file_header, sizeof(file_header));
		file.resize(sizeof(file_header) + rtc_compress(file.data() + sizeof(file_header),
			u32(file.size() - sizeof(file_header)), stream.pointer(), stream.tell()));
	}

	if (!script_data.written() || !FS.file_replace(file_name, file.data(), u32(file.size())))
		return (false);

	script_data.keep_new();
	return (true);
}

bool CALifeStorageManager::save(LPCSTR save_name, bool update_name)
{
	PROF_EVENT();
	string_path save;
	xr_strcpy(save, m_save_name);

	string_path temp;
	m_save_failed = !set_save_name(save_name);
	if (!m_save_failed)
	{
		FS.update_path(temp, "$game_saves$", m_save_name);
		m_save_failed = !write_save(temp);
	}
	if (m_save_failed)
	{
		Msg("! Cannot save the game '%s'. An older file with this name is unchanged.", save_name ? save_name : "");
		xr_strcpy(m_save_name, save);
		return (false);
	}

	if (save_name && *save_name)
		xr_strcpy(g_last_saved_game, save_name);
	Msg("* Game %s is successfully saved to file '%s'", m_save_name, temp);

	//Alundaio: To get the savegame fname to make our own custom save states
#ifdef ENGINE_LUA_ALIFE_STORAGE_MANAGER_CALLBACKS
	::luabind::functor<void> funct2;
	if (ai().script_engine().functor("alife_storage_manager.CALifeStorageManager_save", funct2))
		funct2((LPCSTR)m_save_name);
#endif
	//-Alundaio

	if (!update_name)
		xr_strcpy(m_save_name, save);
	return (true);
}

void CALifeStorageManager::load(void* buffer, const u32& buffer_size, LPCSTR file_name)
{
	//Alundaio: So we can get the fname to make our own custom save states
#ifdef ENGINE_LUA_ALIFE_STORAGE_MANAGER_CALLBACKS
	::luabind::functor<void> funct;
	if (ai().script_engine().functor("alife_storage_manager.CALifeStorageManager_load", funct))
	{
#if defined(XR_PLATFORM_POSIX)
		string_path native_file_name;
		xr_strcpy(native_file_name, file_name);
		convert_path_separators(native_file_name);
		funct(native_file_name);
#else
		funct(file_name);
#endif
	}
#endif
	//-Alundaio

	IReader source(buffer, buffer_size);
	header().load(source);
	time_manager().load(source);
	spawns().load(source, file_name);
	graph().on_load();
	objects().load(source);

	VERIFY(can_register_objects());
	can_register_objects(false);
	CALifeObjectRegistry::OBJECT_REGISTRY::iterator B = objects().objects().begin();
	CALifeObjectRegistry::OBJECT_REGISTRY::iterator E = objects().objects().end();
	CALifeObjectRegistry::OBJECT_REGISTRY::iterator I;
	for (I = B; I != E; ++I)
	{
		ALife::_OBJECT_ID id = (*I).second->ID;
		(*I).second->ID = server().PerformIDgen(id);
		VERIFY(id == (*I).second->ID);
		register_object((*I).second, false);
	}

	registry().load(source);

	can_register_objects(true);

	for (I = B; I != E; ++I)
		(*I).second->on_register();

	if (!g_pGameLevel)
		return;

	Level().autosave_manager().on_game_loaded();
}

bool CALifeStorageManager::load(LPCSTR save_name)
{
	CTimer timer;
	timer.Start();

	string_path save;
	xr_strcpy(save, m_save_name);
	if (!set_save_name(save_name))
		return (false);

	string_path file_name;
	FS.update_path(file_name, "$game_saves$", m_save_name);

	if (save_name && *save_name)
		xr_strcpy(g_last_saved_game, save_name);
	xr_strcpy(g_bug_report_file, file_name);

	if (!FS.exist(file_name))
	{
		Msg("* Cannot find saved game %s", file_name);
		xr_strcpy(m_save_name, save);
		return (false);
	}

	// CGamePersistent::CanStart() and the console have checked the file already.
	xr_vector<u8> source_data;
	CHECK_OR_EXIT(CSavedGameWrapper::read_saved_game(file_name, source_data),
	              make_string("%s\nSaved game version mismatch or saved game is corrupted",file_name));
	CSavedScriptData repaired(m_save_name);
	/*
		string512					temp;
		strconcat					(sizeof(temp),temp,CStringTable().translate("st_loading_saved_game").c_str()," \"",save_name,SAVE_EXTENSION,"\"");
		g_pGamePersistent->LoadTitle(temp);
	*/
	g_pGamePersistent->LoadTitle();

	unload();
	reload(m_section);

	load(source_data.data(), u32(source_data.size()), file_name);

	groups().on_after_game_load();

	VERIFY(graph().actor());

	Msg("* Game %s is successfully loaded from file '%s' (%.3fs)", m_save_name, file_name, timer.GetElapsed_sec());

	return (true);
}

void CALifeStorageManager::save(NET_Packet& net_packet)
{
	PROF_EVENT();
	prepare_objects_for_save();

	shared_str game_name;
	net_packet.r_stringZ(game_name);
	save(*game_name, !!net_packet.r_u8());
}

void CALifeStorageManager::prepare_objects_for_save()
{
	PROF_EVENT();
	Level().ClientSend();
	Level().ClientSave();
}
