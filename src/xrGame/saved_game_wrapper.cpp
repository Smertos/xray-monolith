////////////////////////////////////////////////////////////////////////////
//	Module 		: saved_game_wrapper.cpp
//	Created 	: 21.02.2006
//  Modified 	: 21.02.2006
//	Author		: Dmitriy Iassenev
//	Description : saved game wrapper class
////////////////////////////////////////////////////////////////////////////
#ifdef XR_MODULES
#include <unistd.h>
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.engine24;
import xr.game.base14;
import xr.game.base16;
import xr.game.base21;
import xr.game.main40;
import xr.game.main41;
import xr.game.main47;
import xr.game.main48;
import xr.game.main49;
import xr.game.main72;
#endif

#ifndef XR_MODULES
#include "StdAfx.h"
#include "saved_game_wrapper.h"
#include "alife_time_manager.h"
#include "alife_object_registry.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "ai_space.h"
#include "game_graph.h"
#include "alife_simulator_header.h"
#include "alife_simulator.h"
#include "alife_spawn_registry.h"
#endif

#include <filesystem>

extern LPCSTR alife_section;

LPCSTR CSavedGameWrapper::saved_game_full_name(LPCSTR saved_game_name, string_path& result)
{
	string_path temp;
	strconcat(sizeof(temp), temp, saved_game_name,SAVE_EXTENSION);
	FS.update_path(result, "$game_saves$", temp);
	return (result);
}

bool CSavedGameWrapper::saved_game_exist(LPCSTR saved_game_name)
{
	string_path file_name;
	return (!!FS.exist(saved_game_full_name(saved_game_name, file_name)));
}

static bool read_saved_game(IReader& stream, xr_vector<u8>& data)
{
	if (stream.length() < 3 * sizeof(u32))
		return (false);

	if (stream.r_u32() != u32(-1))
		return (false);

	if (stream.r_u32() < ALIFE_VERSION)
		return (false);

	// The compression makes data at most 255 times smaller.
	const u32 size = stream.r_u32();
	if (!size || size / 256 > u32(stream.elapsed()))
		return (false);

	data.resize(size);
	return (rtc_decompress(data.data(), size, stream.pointer(), stream.elapsed()) == size);
}

bool CSavedGameWrapper::read_saved_game(LPCSTR file_name, xr_vector<u8>& data)
{
	IReader* stream = FS.exist(file_name) ? FS.r_open(file_name) : nullptr;
	if (!stream)
		return (false);

	const bool result = ::read_saved_game(*stream, data);
	FS.r_close(stream);
	return (result);
}

bool CSavedGameWrapper::valid_saved_game(LPCSTR saved_game_name)
{
	string_path file_name;
	xr_vector<u8> data;
	return (read_saved_game(saved_game_full_name(saved_game_name, file_name), data));
}

CSavedScriptData::CSavedScriptData(LPCSTR save_name)
{
	// As alife_storage_manager.script does it
	string_path name;
	xr_strcpy(name, save_name);
	*strext(name) = 0;
	xr_strcat(name, ".scoc");
	xr_strlwr(name);
	FS.update_path(m_file, "$game_saves$", name);
#if defined(XR_PLATFORM_POSIX)
	convert_path_separators(m_file);
#endif
	strconcat(sizeof(m_backup), m_backup, m_file, ".bak");
	if (exists(m_backup))
		repair(save_name);
}

CSavedScriptData::~CSavedScriptData()
{
	if (m_protected)
		replace_file(m_backup, m_file);
}

bool CSavedScriptData::exists(LPCSTR path)
{
	std::error_code error;
	return (std::filesystem::exists(path, error));
}

void CSavedScriptData::repair(LPCSTR save_name)
{
	std::error_code error;
	const std::filesystem::path file(m_file);
	bool finished = false;
	for (const auto& entry : std::filesystem::directory_iterator(file.parent_path(), error))
	{
		// The engine writes its file last.
		if (!_stricmp(entry.path().filename().string().c_str(), save_name) && exists(m_file))
			finished = entry.last_write_time(error) >= std::filesystem::last_write_time(file, error);
	}

	if (finished)
	{
		unlink(m_backup);
		return;
	}
	Msg("! The game stopped while it saved '%s'. The older saved game is used.", save_name);
	replace_file(m_backup, m_file);
}

bool CSavedScriptData::protect()
{
	if (!exists(m_file))
		return (true);

	m_protected = replace_file(m_file, m_backup);
	return (m_protected);
}

bool CSavedScriptData::written()
{
	FILE* file = fopen(m_file, "r+b");
	if (!file)
		return (true); // The scripts do not write one.

	const bool result = sync_file(file);
	fclose(file);
	return (result);
}

void CSavedScriptData::keep_new()
{
	if (m_protected && exists(m_file))
	{
		unlink(m_backup);
		m_protected = false;
	}
}

CSavedGameWrapper::CSavedGameWrapper(LPCSTR saved_game_name)
{
	string_path file_name;
	saved_game_full_name(saved_game_name, file_name);
	R_ASSERT3(FS.exist(file_name), "There is no saved game ", file_name);

	xr_vector<u8> source_data;
	if (!read_saved_game(file_name, source_data))
	{
		CALifeTimeManager time_manager(alife_section);
		m_game_time = time_manager.game_time();
		m_actor_health = 1.f;
		m_level_id = _LEVEL_ID(-1);
		m_level_name = "";
		return;
	}

	IReader reader(source_data.data(), int(source_data.size()));

	{
		CALifeTimeManager time_manager(alife_section);
		time_manager.load(reader);
		m_game_time = time_manager.game_time();
	}

	{
		R_ASSERT2(reader.find_chunk(OBJECT_CHUNK_DATA), "Can't find chunk OBJECT_CHUNK_DATA!");
		u32 count = reader.r_u32();
		VERIFY(count > 0);
		CSE_ALifeDynamicObject* object = CALifeObjectRegistry::get_object(reader);
		VERIFY(object->ID == 0);
		CSE_ALifeCreatureActor* actor = smart_cast<CSE_ALifeCreatureActor*>(object);
		VERIFY(actor);

		m_actor_health = actor->get_health();

		IReader* chunk = reader.open_chunk(SPAWN_CHUNK_DATA);
		R_ASSERT2(chunk, "Spawn version mismatch - REBUILD SPAWN!");

		string_path spawn_file_name;
		{
			IReader* sub_chunk = chunk->open_chunk(0);
			if (!sub_chunk)
			{
				chunk->close();
				F_entity_Destroy(object);
				m_level_id = _LEVEL_ID(-1);
				m_level_name = "";
				return;
			}
			sub_chunk->r_stringZ(spawn_file_name, sizeof(spawn_file_name));
			sub_chunk->close();
		}

		chunk->close();

		if (!FS.exist(file_name, "$game_spawn$", spawn_file_name, ".spawn"))
		{
			F_entity_Destroy(object);
			m_level_id = _LEVEL_ID(-1);
			m_level_name = "";
			return;
		}

		IReader* spawn = NULL;
		bool b_destroy_spawn = true;
		if (ai().get_alife() && ai().alife().spawns().get_spawn_name() == spawn_file_name)
		{
			spawn = ai().alife().spawns().get_spawn_file();
			b_destroy_spawn = false;
		}
		else
			spawn = FS.r_open(file_name);

		if (!spawn)
		{
			F_entity_Destroy(object);
			m_level_id = _LEVEL_ID(-1);
			m_level_name = "";
			return;
		}

		chunk = spawn->open_chunk(4);
		if (!chunk)
		{
			F_entity_Destroy(object);
			if (b_destroy_spawn)
				FS.r_close(spawn);
			m_level_id = _LEVEL_ID(-1);
			m_level_name = "";
			return;
		}

		{
			CGameGraph graph(*chunk);
			m_level_id = graph.vertex(object->m_tGraphID)->level_id();
			m_level_name = graph.header().level(m_level_id).name();
		}

		chunk->close();
		if (b_destroy_spawn)
			FS.r_close(spawn);
		F_entity_Destroy(object);
	}
}
