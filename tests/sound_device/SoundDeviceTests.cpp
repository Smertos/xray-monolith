// The game must start and keep running without a sound device, and must use a
// device that appears later. OpenAL Soft runs with its driver "null", and the
// functions below decide which devices are plugged in.
#include "StdAfx.h"

#include "../../src/xrSound/SoundRender_CoreA.h"

#include <AL/alext.h>
#include <dlfcn.h>
#include <vorbis/vorbisenc.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

extern int psSoundTargets;
extern int psSoundCacheSizeMB;

namespace sound_device_tests
{
bool simulated = false;
std::atomic<bool> busy = false; // Another program uses the devices.
std::atomic<int> opening_time = 0; // ms
std::vector<std::string> plugged;
std::map<std::string, int> openings_left; // for devices that fail after some tries
std::map<ALCdevice*, std::string> opened;
// The game searches for devices on another thread.
std::recursive_mutex devices_lock;

template <typename Function>
Function original(const char* name)
{
    return reinterpret_cast<Function>(dlsym(RTLD_NEXT, name));
}

void plug(std::vector<std::string> devices)
{
    std::scoped_lock lock(devices_lock);
    plugged = std::move(devices);
}

bool is_plugged(const std::string& name)
{
    std::scoped_lock lock(devices_lock);
    return std::find(plugged.begin(), plugged.end(), name) != plugged.end();
}
} // namespace sound_device_tests

// These hide the functions of the OpenAL library.
extern "C" ALCdevice* alcOpenDevice(const ALCchar* name)
{
    using namespace sound_device_tests;
    static const auto open = original<LPALCOPENDEVICE>("alcOpenDevice");
    if (!simulated)
        return open(name);
    std::this_thread::sleep_for(std::chrono::milliseconds(opening_time));
    if (busy || !name || !is_plugged(name))
        return nullptr;
    std::scoped_lock lock(devices_lock);
    const auto left = openings_left.find(name);
    if (left != openings_left.end() && left->second-- <= 0)
        return nullptr;
    ALCdevice* device = open(nullptr);
    opened[device] = name;
    return device;
}

extern "C" ALCboolean alcCloseDevice(ALCdevice* device)
{
    static const auto close = sound_device_tests::original<LPALCCLOSEDEVICE>("alcCloseDevice");
    std::scoped_lock lock(sound_device_tests::devices_lock);
    sound_device_tests::opened.erase(device);
    return close(device);
}

extern "C" const ALCchar* alcGetString(ALCdevice* device, ALCenum parameter)
{
    using namespace sound_device_tests;
    static const auto get = original<LPALCGETSTRING>("alcGetString");
    static std::string names;
    if (!simulated || device)
        return get(device, parameter);
    std::scoped_lock lock(devices_lock);
    if (parameter == ALC_DEFAULT_DEVICE_SPECIFIER)
        return plugged.empty() ? nullptr : plugged[0].c_str();
    if (parameter != ALC_ALL_DEVICES_SPECIFIER)
        return get(device, parameter);
    names.clear();
    for (const std::string& name : plugged)
        names.append(name).push_back('\0');
    return names.c_str();
}

extern "C" void alcGetIntegerv(ALCdevice* device, ALCenum parameter, ALCsizei size, ALCint* values)
{
    using namespace sound_device_tests;
    static const auto get = original<LPALCGETINTEGERV>("alcGetIntegerv");
    get(device, parameter, size, values);
    std::scoped_lock lock(devices_lock);
    const auto entry = opened.find(device);
    if (parameter == ALC_CONNECTED && entry != opened.end())
        *values = is_plugged(entry->second);
}

namespace sound_device_tests
{
void require(bool condition, const char* message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

// Half a second of a tone, or a second at half the rate. With attributes, it carries
// what the sound editor of the game writes into a file.
void write_tone(const std::string& path, long rate = 44100, bool attributes = false)
{
    FILE* file = std::fopen(path.c_str(), "wb");
    require(file != nullptr, "cannot write the sound");
    vorbis_info info;
    vorbis_comment comment;
    vorbis_dsp_state state;
    vorbis_block block;
    ogg_stream_state stream;
    ogg_page page;
    ogg_packet packet, comment_packet, code_packet;
    vorbis_info_init(&info);
    require(vorbis_encode_init_vbr(&info, 1, rate, 0.1f) == 0, "cannot encode the sound");
    vorbis_comment_init(&comment);
    struct
    {
        u32 version = 3;
        float min_distance = 2.f, max_distance = 50.f, volume = 0.5f;
        u32 type = 7;
        float ai_distance = 33.f;
    } values;
    char* values_text = reinterpret_cast<char*>(&values);
    int values_length = sizeof(values);
    vorbis_comment written = comment;
    if (attributes)
    {
        written.user_comments = &values_text;
        written.comment_lengths = &values_length;
        written.comments = 1;
    }
    vorbis_analysis_init(&state, &info);
    vorbis_block_init(&state, &block);
    ogg_stream_init(&stream, 1);
    const auto write_page = [&] {
        std::fwrite(page.header, 1, page.header_len, file);
        std::fwrite(page.body, 1, page.body_len, file);
    };

    vorbis_analysis_headerout(&state, &written, &packet, &comment_packet, &code_packet);
    ogg_stream_packetin(&stream, &packet);
    ogg_stream_packetin(&stream, &comment_packet);
    ogg_stream_packetin(&stream, &code_packet);
    while (ogg_stream_flush(&stream, &page))
        write_page();

    constexpr int count = 22050;
    float** samples = vorbis_analysis_buffer(&state, count);
    for (int index = 0; index != count; ++index)
        samples[0][index] = 0.2f * sinf(index * 0.06f);
    vorbis_analysis_wrote(&state, count);
    vorbis_analysis_wrote(&state, 0);
    while (vorbis_analysis_blockout(&state, &block) == 1)
    {
        vorbis_analysis(&block, nullptr);
        vorbis_bitrate_addblock(&block);
        while (vorbis_bitrate_flushpacket(&state, &packet))
        {
            ogg_stream_packetin(&stream, &packet);
            while (ogg_stream_pageout(&stream, &page))
                write_page();
        }
    }
    while (ogg_stream_flush(&stream, &page))
        write_page();

    ogg_stream_clear(&stream);
    vorbis_block_clear(&block);
    vorbis_dsp_clear(&state);
    vorbis_comment_clear(&comment);
    vorbis_info_clear(&info);
    std::fclose(file);
}

int heard = 0;

void __stdcall on_sound(ref_sound_data_ptr, float)
{
    ++heard;
}

float longest_frame = 0.f;

void frame()
{
    CTimer timer;
    timer.Start();
    ::Sound->update(Fvector().set(0, 0, 0), Fvector().set(0, 0, 1), Fvector().set(0, 1, 0));
    longest_frame = std::max(longest_frame, timer.GetElapsed_sec());
    Sleep(10);
}

void start_sound()
{
    CSound_manager_interface::_create(0);
    CSound_manager_interface::_create(1);
    SoundRenderA->fDeviceCheckInterval = 0.2f;
    SoundRenderA->fDeviceRetryInterval = 1.f;
    ::Sound->set_handler(on_sound);
}

template <typename Condition>
bool wait_for(Condition condition, float seconds)
{
    CTimer timer;
    timer.Start();
    while (!condition() && timer.GetElapsed_sec() < seconds)
        frame();
    return condition();
}

// Empty for the silent device
std::string current_device()
{
    std::scoped_lock lock(devices_lock);
    const auto entry = opened.find(alcGetContextsDevice(alcGetCurrentContext()));
    return entry == opened.end() ? std::string() : entry->second;
}

bool uses(const char* name)
{
    return !SoundRenderA->is_silent() && current_device() == name;
}

int rendered_sounds()
{
    CSound_stats stats;
    ::Sound->statistic(&stats, nullptr);
    return stats._rendered;
}

int log_lines(const char* text)
{
    int count = 0;
    xr_string line;
    for (int index = 0; index != int(LogLineCount()); ++index)
        count += LogLine(index, line) && strstr(line.c_str(), text);
    return count;
}

// Sounds end in time and the AI hears them, with any device and with none.
void play_a_sound(ref_sound& tone)
{
    heard = 0;
    // The sound system passes the object on, but does not use it.
    tone.play(reinterpret_cast<CObject*>(&heard));
    require(wait_for([&] { return rendered_sounds() == 1; }, 1.f), "a sound did not start");
    require(wait_for([&] { return !tone._feedback(); }, 2.f), "a sound did not end");
    require(heard > 0, "the AI did not hear a sound");
}

constexpr int many = 40;

void write_sounds(const std::string& name)
{
    write_tone("./" + name + ".ogg");
    write_tone("./$no_sound.ogg");
    write_tone("./" + name + "_attributes.ogg", 44100, true);
    write_tone("./" + name + "_rate.ogg", 22050);
    for (int index = 0; index != many; ++index)
        write_tone("./" + name + std::to_string(index) + ".ogg");
}

// A file is read when somebody needs what it says, or before that on another thread.
void read_sounds(const std::string& name)
{
    const auto lasts = [](float seconds, float expected) { return seconds >= expected && seconds < expected + 0.2f; };
    ref_sound all[many];
    for (int index = 0; index != many; ++index)
        all[index].create((name + std::to_string(index)).c_str(), st_Effect, 1);

    // Nobody has read these when they are created, or the other thread is just doing it.
    ref_sound sound, copy, played;
    sound.create((name + "_attributes").c_str(), st_Effect, sg_SourceType);
    copy.clone(sound, st_Effect, sg_SourceType);
    played.clone(sound, st_Effect, 5);
    played.play(nullptr);
    require(played._feedback()->get_params()->max_ai_distance == 33.f, "the AI hears a sound at a wrong distance");
    require(played._feedback()->get_params()->max_distance == 50.f, "a sound has a wrong distance");
    require(played._g_type() == 5 && copy._g_type() == 7 && sound._g_type() == 7, "a sound has a wrong type");
    require(lasts(copy.get_length_sec(), 0.5f), "a sound has a wrong length");
    played.stop();
    copy.clone(sound, st_Effect, sg_SourceType);
    require(copy._g_type() == 7 && lasts(copy.get_length_sec(), 0.5f), "a copy differs from its sound");
    copy.attach_tail((name + "0").c_str());
    require(lasts(copy.get_length_sec(), 1.f), "a sound with a tail has a wrong length");
    require(lasts(sound.get_length_sec(), 0.5f), "a tail changed another sound");

    // Two threads need the same sounds, and a third one reads them.
    float lengths[2][many];
    const auto ask = [&](float* length) {
        for (int index = 0; index != many; ++index)
            length[index] = all[index]._handle()->length_sec();
    };
    std::thread other([&] { ask(lengths[0]); });
    ask(lengths[1]);
    other.join();
    for (int index = 0; index != many; ++index)
        require(lasts(lengths[0][index], 0.5f) && lengths[0][index] == lengths[1][index], "a thread got a wrong length");

    const std::string missing = name + "_missing";
    sound.create(missing.c_str(), st_Effect, 1);
    require(log_lines(("! Can't find sound '" + missing).c_str()) == 1, "the log does not name a missing sound at once");
    require(lasts(sound.get_length_sec(), 0.5f), "a missing sound has no substitute");

    // The log tells that this file was read, though nobody asked for it.
    const std::string rate = "! Warning: Invalid source rate";
    sound.create((name + "_rate").c_str(), st_Effect, 1);
    require(wait_for([&] { return log_lines(rate.c_str()) == 1; }, 5.f), "a sound was not read ahead");
    require(sound.get_length_sec() == 0.f && log_lines(rate.c_str()) == 1, "a sound was read twice");
}
} // namespace sound_device_tests

// SoundDeviceTests            devices come and go
// SoundDeviceTests no-driver  OpenAL Soft itself finds no driver
int SoundDeviceTests(int argument_count, char** arguments)
{
    using namespace sound_device_tests;
    simulated = argument_count < 2 || std::strcmp(arguments[1], "no-driver") != 0;
    setenv("ALSOFT_DRIVERS", simulated ? "null" : "none", 1);

    Core._initialize("sound_device", nullptr, FALSE);
    // The two tests may run at the same time.
    const std::string name = simulated ? "sound_device_tone" : "sound_no_driver_tone";
    write_sounds(name);
    FS.append_path("$game_sounds$", "./", nullptr, FALSE);
    FS.append_path("$game_data$", "./sound_device_data/", nullptr, FALSE);
    FS.append_path("$level$", "./sound_device_level/", nullptr, FALSE);
    psSoundTargets = 8;
    psSoundCacheSizeMB = 16;

    start_sound();
    require(SoundRenderA->is_silent() && ::Sound->is_ready(), "the game did not start without a device");
    ref_sound tone;
    tone.create(name.c_str(), st_Effect, 1);
    play_a_sound(tone);
    require(log_lines("! SOUND: No usable sound device") == 1, "the log does not name the problem once");
    read_sounds(name);

    if (simulated)
    {
        plug({"First"});
        require(wait_for([] { return uses("First"); }, 4.f), "a new device was not used");
        play_a_sound(tone);

        tone.play(nullptr, sm_Looped);
        require(wait_for([] { return rendered_sounds() == 1; }, 1.f), "a looped sound did not start");
        plug({"First", "Second"});
        wait_for([] { return false; }, 0.1f);
        plug({"Second"});
        require(wait_for([] { return uses("Second"); }, 4.f), "the remaining device was not used");
        frame();
        require(tone._feedback() && rendered_sounds() == 1, "a sound did not continue on the remaining device");

        // The game updates the sound on its second thread. The main thread renders
        // meanwhile, shows rs_stats and mutes the sound while a level appears.
        {
            std::atomic<bool> stop = false;
            std::thread main_thread([&] {
                while (!stop)
                {
                    require(rendered_sounds() <= 1, "the statistics are wrong");
                    ::Sound->set_master_volume(0.f);
                    ::Sound->set_master_volume(1.f);
                }
            });
            for (const char* name : {"First", "Second", "First", "Second"})
            {
                plug({name});
                require(wait_for([&] { return uses(name); }, 4.f), "a device was not used beside a busy main thread");
            }
            stop = true;
            main_thread.join();
        }

        plug({});
        // A sound that starts again while the device changes
        tone.play(nullptr, sm_Looped);
        SoundRenderA->bPendingDeviceListRefresh = TRUE;
        frame();
        require(SoundRenderA->is_silent(), "the last device was removed, but is still in use");
        frame();
        require(tone._feedback() && rendered_sounds() == 1, "a sound did not continue without a device");

        // The list does not change when the device is ready.
        busy = true;
        plug({"Second"});
        wait_for([] { return !SoundRenderA->is_silent(); }, 0.6f);
        require(SoundRenderA->is_silent(), "a busy device is in use");
        busy = false;
        require(wait_for([] { return uses("Second"); }, 2.f), "a device that was busy was not tried again");

        plug({});
        require(wait_for([] { return SoundRenderA->is_silent(); }, 2.f), "a removed device is in use");
        busy = true;
        plug({"Second"});
        SoundRenderA->fDeviceRetryInterval = 60.f;
        wait_for([] { return false; }, 0.6f);
        busy = false;
        ::Sound->_restart(); // snd_restart
        require(wait_for([] { return uses("Second"); }, 1.f), "snd_restart did not use the device");

        // Bluetooth, for example
        plug({});
        require(wait_for([] { return SoundRenderA->is_silent(); }, 2.f), "a removed device is in use");
        opening_time = 300;
        plug({"First"});
        longest_frame = 0.f;
        require(wait_for([] { return uses("First"); }, 4.f), "a slow device was not used");
        opening_time = 0;
        require(longest_frame < 0.2f, "a slow device stopped the frames");

        // Each search opens a device once to see if it works.
        snd_device_name = "First";
        plug({"Second", "First"});
        {
            std::scoped_lock lock(devices_lock);
            openings_left = {{"First", 1}};
            for (auto& entry : opened)
                entry.second = "Removed";
        }
        require(wait_for([] { return uses("Second"); }, 2.f), "the default device did not replace the chosen one");
        tone.stop();
        play_a_sound(tone);

        tone.destroy();
        CSound_manager_interface::_destroy();
        snd_device_name = "First";
        openings_left = {{"First", 1}};
        start_sound();
        require(uses("Second"), "the game did not start with the default device");

        // Quitting while a device is being opened
        openings_left.clear();
        plug({});
        require(wait_for([] { return SoundRenderA->is_silent(); }, 2.f), "a removed device is in use");
        opening_time = 300;
        plug({"First"});
        wait_for([] { return false; }, 0.4f);
    }

    tone.destroy();
    // Quitting while sounds are being read
    ref_sound late[many];
    for (int index = 0; index != many; ++index)
        late[index].create(("missing" + std::to_string(index)).c_str(), st_Effect, 1);
    for (ref_sound& sound : late)
        sound.destroy();
    CSound_manager_interface::_destroy();
    require(opened.empty(), "a device was not closed");
    std::puts("sound device: ok");
    std::fflush(stdout);
    std::_Exit(EXIT_SUCCESS);
}
