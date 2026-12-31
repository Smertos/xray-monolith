#include "stdafx.h"
#pragma hdrstop

#include "SoundRender_Core.h"
#include "SoundRender_Source.h"
#include "../xrCore/ScopeLock.hpp"

CSoundRender_Source* CSoundRender_Core::i_create_source(LPCSTR name)
{
	// Search
	string256 id;
	xr_strcpy(id, name);
	strlwr(id);
	if (strext(id)) *strext(id) = 0;
	auto it = s_sources.find(id);
	if (it != s_sources.end())
	{
		return it->second;
	}

	// Load a _new one
	CSoundRender_Source* S = xr_new<CSoundRender_Source>();
	S->load(id);
	s_sources.insert({id, S});
	read_ahead(S);
	return S;
}

void CSoundRender_Core::read_ahead(CSoundRender_Source* S)
{
	{
		std::lock_guard lock(header_lock);
		headers_to_read.push_back(S);
		if (!header_thread.joinable())
			header_thread = std::thread([this] { read_headers(); });
	}
	header_wake.notify_one();
}

void CSoundRender_Core::read_headers()
{
	thread_name("X-RAY Sound headers");
	_initialize_cpu_thread();

	std::unique_lock lock(header_lock);
	for (;;)
	{
		header_wake.wait(lock, [this] { return header_stop || !headers_to_read.empty(); });
		if (header_stop) return;
		CSoundRender_Source* S = headers_to_read.front();
		headers_to_read.pop_front();
		lock.unlock();
		S->need_header();
		lock.lock();
	}
}

void CSoundRender_Core::stop_reading_ahead()
{
	{
		std::lock_guard lock(header_lock);
		header_stop = true;
		headers_to_read.clear();
	}
	header_wake.notify_one();
	if (header_thread.joinable())
		header_thread.join();
	header_stop = false;
}

void CSoundRender_Core::i_destroy_source(CSoundRender_Source* S)
{
	// No actual destroy at all
}

void CSoundRender_Core::i_create_all_sources()
{
	PROF_EVENT();
	CTimer T;
	T.Start();

	FS_FileSet flist;
	FS.file_list(flist, "$game_sounds$", FS_ListFiles, "*.ogg");
	const size_t sizeBefore = s_sources.size();

	Lock lock;
	const auto processFile = [&](const FS_File& file)
	{
		string256 id;
		xr_strcpy(id, file.name.c_str());

		xr_strlwr(id);
		if (strext(id))
			*strext(id) = 0;

		{
			ScopeLock scope(&lock);
			const auto it = s_sources.find(id);
			if (it != s_sources.end())
				return;
			UNUSED(scope);
		}

		CSoundRender_Source* S = new CSoundRender_Source();
		S->load(id);
		S->need_header();

		lock.Enter();
		s_sources.insert({ id, S });
		lock.Leave();
	};

	for (const FS_File& file : flist)
		processFile(file);

	Msg("Finished creating %zu sound sources. Duration: %d ms", s_sources.size() - sizeBefore, T.GetElapsed_ms());
}
