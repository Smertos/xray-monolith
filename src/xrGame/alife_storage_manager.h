////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_storage_manager.h
//	Created 	: 25.12.2002
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife Simulator storage manager
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "alife_simulator_base.h"

class NET_Packet;

class CALifeStorageManager : public virtual CALifeSimulatorBase
{
	friend class CALifeUpdatePredicate;
protected:
	typedef CALifeSimulatorBase inherited;

protected:
	string_path m_save_name;
	LPCSTR m_section;

private:
	void prepare_objects_for_save();
	void load(void* buffer, const u32& buffer_size, LPCSTR file_name);
	// Without a name, the last one is used again.
	bool set_save_name(LPCSTR save_name);
	bool write_save(LPCSTR file_name);
	bool m_save_failed = false;

public:
	IC CALifeStorageManager(xrServer* server, LPCSTR section);
	virtual ~CALifeStorageManager();
	bool load(LPCSTR save_name = 0);
	// Returns false if the game could not be saved. The old file is unchanged then.
	bool save(LPCSTR save_name = 0, bool update_name = true);
	void save(NET_Packet& net_packet);
	bool save_failed() const { return (m_save_failed); }
};

#include "alife_storage_manager_inline.h"
