#ifndef SoundRender_SourceH
#define SoundRender_SourceH
#pragma once

#include "SoundRender_Cache.h"

#include <mutex>

// refs
struct OggVorbis_File;

class XRSOUND_EDITOR_API CSoundRender_Source : public CSound_source
{
public:
	shared_str pname;
	shared_str fname;
	cache_cat CAT;

	float fTimeTotal;
	u32 dwBytesTotal;

	WAVEFORMATEX m_wformat;

	float m_fBaseVolume;
	float m_fMinDist;
	float m_fMaxDist;
	float m_fMaxAIDist;
	u32 m_uGameType;
private:
	void i_decompress_fr(OggVorbis_File* ovf, char* dest, u32 size);
	void LoadWave();
	std::once_flag header_read;
public:
	CSoundRender_Source();
	~CSoundRender_Source();

	// Finds the file, but does not read it.
	void load(LPCSTR name);
	// Reads the length, the format and the distances at the first call. Any thread may
	// call it. The fields above are valid after it, the functions below call it.
	void need_header() { std::call_once(header_read, [this] { LoadWave(); }); }
	// Before an emitter uses the sound
	void prepare_to_play();
	void unload();
	void decompress(u32 line, OggVorbis_File* ovf);

	virtual float length_sec() { need_header(); return fTimeTotal; }
	virtual u32 game_type() { need_header(); return m_uGameType; }
	virtual LPCSTR file_name() const { return *fname; }
	virtual u16 channels_num() { need_header(); return m_wformat.nChannels; }
	virtual u32 bytes_total() { need_header(); return dwBytesTotal; }
};
#endif
