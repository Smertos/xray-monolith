////////////////////////////////////////////////////////////////////////////
//	Module 		: saved_game_wrapper.h
//	Created 	: 21.02.2006
//  Modified 	: 21.02.2006
//	Author		: Dmitriy Iassenev
//	Description : saved game wrapper class
////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef XR_MODULES
#include "alife_space.h"
#include "game_graph_space.h"
#include "script_export_space.h"
#endif

class CSavedGameWrapper
{
public:
	typedef ALife::_TIME_ID _TIME_ID;
	typedef GameGraph::_LEVEL_ID _LEVEL_ID;

private:
	_TIME_ID m_game_time;
	_LEVEL_ID m_level_id;
	shared_str m_level_name;
	float m_actor_health;

public:
	CSavedGameWrapper(LPCSTR saved_game_name);
	static LPCSTR saved_game_full_name(LPCSTR saved_game_name, string_path& result);
	static bool saved_game_exist(LPCSTR saved_game_name);
	// Reads the whole file. Returns false if it is missing, too old or damaged.
	static bool valid_saved_game(LPCSTR saved_game_name);
	static bool read_saved_game(LPCSTR file_name, xr_vector<u8>& data);
	inline const _TIME_ID& game_time() const;
	inline const _LEVEL_ID& level_id() const;
	inline LPCSTR level_name() const;
	inline const float& actor_health() const;
DECLARE_SCRIPT_REGISTER_FUNCTION
};

// The scripts keep their half of a saved game in <name>.scoc. They overwrite it
// before the engine writes <name>.scop, so without help a save that fails would
// leave halves that do not match. This keeps the old file until both are written.
class CSavedScriptData
{
public:
	// The argument is the name of the .scop file. This also repairs a save that
	// the game could not finish, for example because it crashed.
	explicit CSavedScriptData(LPCSTR save_name);
	// Puts the old file back.
	~CSavedScriptData();

	// Before the scripts write their file:
	bool protect();
	// Puts their file on the disk.
	bool written();
	// The engine has written its file as well.
	void keep_new();
	static LPCSTR longest_extension() { return (".scoc.bak"); }

private:
	static bool exists(LPCSTR path);
	void repair(LPCSTR save_name);

	string_path m_file;
	string_path m_backup;
	bool m_protected = false;
};

#include "saved_game_wrapper_inline.h"
