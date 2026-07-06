#include "xrCore.h"
#include "LocatorAPI.h"
#include "FS.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>
#include <windows.h>

enum Console_mark : int;

XRCORE_API u32 build_id = 0;
XRCORE_API LPCSTR build_date = "archive_probe";

bool is_console_mark(Console_mark)
{
    return false;
}

void printLuaStack()
{
}

int get_modded_exes_version()
{
    return 0;
}

xr_string get_modded_exes_version_string()
{
    return "archive_probe";
}

LPCSTR get_modded_exes_name()
{
    return "archive_probe";
}

namespace
{
bool read_file(LPCSTR path, xr_vector<u8>& out)
{
    HANDLE file = CreateFile(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        std::printf("expected=open-failed path=%s error=%lu\n", path, GetLastError());
        return false;
    }

    DWORD high = 0;
    DWORD low = GetFileSize(file, &high);
    if (low == INVALID_FILE_SIZE && GetLastError() != NO_ERROR)
    {
        std::printf("expected=size-failed path=%s error=%lu\n", path, GetLastError());
        CloseHandle(file);
        return false;
    }

    if (high != 0)
    {
        std::printf("expected=too-large path=%s\n", path);
        CloseHandle(file);
        return false;
    }

    out.resize(low);
    DWORD read = 0;
    BOOL ok = out.empty() || ReadFile(file, out.data(), low, &read, nullptr);
    CloseHandle(file);

    if (!ok || read != low)
    {
        std::printf("expected=read-failed path=%s read=%lu size=%lu error=%lu\n", path, read, low, GetLastError());
        return false;
    }

    return true;
}

bool write_file(LPCSTR path, const u8* data, u32 size)
{
    HANDLE file = CreateFile(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        std::printf("dump=open-failed path=%s error=%lu\n", path, GetLastError());
        return false;
    }

    DWORD written = 0;
    BOOL ok = size == 0 || WriteFile(file, data, size, &written, nullptr);
    CloseHandle(file);

    if (!ok || written != size)
    {
        std::printf("dump=write-failed path=%s written=%lu size=%u error=%lu\n", path, written, size, GetLastError());
        return false;
    }

    std::printf("dump=written path=%s size=%u\n", path, size);
    return true;
}

void dump_u32_prefix(LPCSTR label, const u8* data, u32 size)
{
    std::printf("%s.prefix_u32=", label);
    const u32 count = std::min<u32>(size / sizeof(u32), 8);
    for (u32 i = 0; i != count; ++i)
    {
        u32 value = 0;
        Memory.mem_copy(&value, data + i * sizeof(u32), sizeof(value));
        std::printf("%s%08x", i ? "," : "", value);
    }
    std::printf("\n");
}
}

int main(int argc, char** argv)
{
    if (argc < 4 || argc > 6)
    {
        std::printf("usage: xray_archive_probe <fsgame.ltx> <fs-alias> <name> [expected-file] [dump-file]\n");
        return 2;
    }

    Core._initialize("xray_archive_probe", nullptr, TRUE, argv[1]);

    const CLocatorAPI::file* desc = FS.exist(argv[2], argv[3]);
    if (!desc)
    {
        std::printf("status=missing alias=%s name=%s\n", argv[2], argv[3]);
        Core._destroy();
        return 1;
    }

    std::printf(
        "status=found source=%s vfs=%08x archive=%s ptr=%u size_real=%u size_compressed=%u crc=%08x\n",
        desc->vfs == 0xffffffff ? "loose" : "archive",
        desc->vfs,
        desc->vfs == 0xffffffff ? "" : *FS.m_archives[desc->vfs].path,
        desc->ptr,
        desc->size_real,
        desc->size_compressed,
        desc->crc
    );

    IReader* reader = FS.r_open(argv[2], argv[3]);
    if (!reader)
    {
        std::printf("status=open-failed alias=%s name=%s\n", argv[2], argv[3]);
        Core._destroy();
        return 1;
    }

    const u32 actual_size = reader->length();
    const u8* actual = static_cast<const u8*>(reader->pointer());
    std::printf("actual.length=%u\n", actual_size);
    dump_u32_prefix("actual", actual, actual_size);

    int result = 0;
    if (argc == 5)
    {
        xr_vector<u8> expected;
        if (!read_file(argv[4], expected))
        {
            result = 1;
        }
        else
        {
            std::printf("expected.length=%u\n", static_cast<u32>(expected.size()));
            dump_u32_prefix("expected", expected.data(), static_cast<u32>(expected.size()));

            const bool equal = actual_size == expected.size()
                && (actual_size == 0 || std::memcmp(actual, expected.data(), actual_size) == 0);
            std::printf("compare=%s\n", equal ? "equal" : "different");
            result = equal ? 0 : 1;
        }
    }

    if (argc == 6 && !write_file(argv[5], actual, actual_size))
        result = 1;

    FS.r_close(reader);
    Core._destroy();
    return result;
}
