// Runs the engine file locator on a temporary game directory. The engine
// separates path components with '\'; on Linux every file it writes must still
// land in real directories.
#include "stdafx.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>

#if !defined(_WIN32)
#include <sys/mman.h>
#include <unistd.h>
#endif

extern LPCSTR log_name();

namespace core_path_tests
{
namespace fs = std::filesystem;

void Require(bool condition, const std::string& message)
{
    if (condition)
        return;
    std::cerr << "FAIL: " << message << std::endl;
    std::_Exit(EXIT_FAILURE);
}

void WriteNative(const fs::path& path, std::string_view text)
{
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

std::string ReadNative(const fs::path& path)
{
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), {}};
}

void WriteEngine(LPCSTR alias, LPCSTR name, std::string_view text)
{
    IWriter* writer = FS.w_open(alias, name);
    Require(writer && writer->valid(), std::string("cannot write ") + name);
    writer->w(text.data(), static_cast<u32>(text.size()));
    FS.w_close(writer);
}

std::string ReadEngine(LPCSTR alias, LPCSTR name)
{
    IReader* reader = FS.r_open(alias, name);
    Require(reader != nullptr, std::string("cannot read ") + name);
    std::string text(static_cast<const char*>(reader->pointer()), reader->length());
    FS.r_close(reader);
    return text;
}

std::string EnginePath(LPCSTR alias, LPCSTR name)
{
    string_path path;
    FS.update_path(path, alias, name);
    return path;
}

void RequireNoBackslashNames(const fs::path& root)
{
    for (const auto& entry : fs::recursive_directory_iterator(root))
        Require(entry.path().filename().string().find('\\') == std::string::npos,
            "a file name contains a backslash: " + entry.path().string());
}

#if !defined(_WIN32)
// Memory behind which nothing can be read, like that of a mapped file.
class TextAtTheEndOfAPage
{
public:
    explicit TextAtTheEndOfAPage(std::string_view text) : size_(text.size())
    {
        memory_ = mmap(nullptr, page_ * 2, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        Require(memory_ != MAP_FAILED && text.size() <= page_ &&
            mprotect(static_cast<char*>(memory_) + page_, page_, PROT_NONE) == 0, "cannot make a mapping");
        std::copy(text.begin(), text.end(), data());
    }
    ~TextAtTheEndOfAPage() { munmap(memory_, page_ * 2); }
    TextAtTheEndOfAPage(const TextAtTheEndOfAPage&) = delete;
    TextAtTheEndOfAPage& operator=(const TextAtTheEndOfAPage&) = delete;
    char* data() const { return static_cast<char*>(memory_) + page_ - size_; }
    IReader reader() const { return IReader(data(), static_cast<int>(size_)); }

private:
    const std::size_t page_ = static_cast<std::size_t>(sysconf(_SC_PAGESIZE));
    const std::size_t size_;
    void* memory_ = nullptr;
};

void CopyingALineStaysInTheMapping()
{
    const TextAtTheEndOfAPage line("line");
    char copy[16];
    char* const destination = copy; // The overload for a pointer.
    Require(strncpy_s(destination, sizeof(copy), line.data(), 4) == 0 && std::string_view(copy) == "line",
        "a line at the end of a mapping was not copied");
    Require(strncpy_s(destination, 4, line.data(), 4) == ERANGE && std::string_view(copy) == "lin",
        "a line that does not fit was not reported");
}

void ReadersStayInTheMapping()
{
    char buffer[8];
    xr_string text;
    shared_str shared;

    const TextAtTheEndOfAPage lines("[a]\r\nb = 1");
    IReader ini = lines.reader();
    ini.r_string(text);
    ini.r_string(buffer, sizeof(buffer));
    Require(text == "[a]" && std::string_view(buffer) == "b = 1" && ini.eof(), "wrong lines");
    ini.seek(0);
    Require(CInifile(&ini).r_u32("a", "b") == 1, "the last line of an .ltx file was not read");

    // The first string is longer than the buffer for the others.
    const TextAtTheEndOfAPage strings(std::string_view("a long string\0b\0last", 20));
    const auto last = [&strings]
    {
        IReader reader = strings.reader();
        reader.skip_stringZ();
        char second[8];
        reader.r_stringZ(second, sizeof(second));
        Require(std::string_view(second) == "b", "a string after a long one is wrong");
        return reader;
    };
    IReader reader = last();
    reader.r_stringZ(buffer, sizeof(buffer));
    Require(std::string_view(buffer) == "last" && reader.eof(), "wrong characters");
    reader = last();
    reader.r_stringZ(text);
    Require(text == "last" && reader.eof(), "wrong xr_string");
    reader = last();
    reader.r_stringZ(shared);
    Require(std::string_view(shared.c_str()) == "last" && reader.eof(), "wrong shared_str");
    reader = last();
    reader.skip_stringZ();
    Require(reader.eof(), "a string was not skipped");
}
#endif

void AFileIsReplacedAsAWhole(const fs::path& root)
{
    const auto replace = [](LPCSTR name, std::string_view text) {
        return FS.file_replace(EnginePath("$game_saves$", name).c_str(), text.data(), static_cast<u32>(text.size()));
    };
    const fs::path saves = root / "appdata/savedgames";
    Require(replace("whole.scop", "first") && ReadEngine("$game_saves$", "whole.scop") == "first",
        "a new file was not written");
    Require(replace("whole.scop", "the second") && ReadEngine("$game_saves$", "whole.scop") == "the second",
        "a file was not replaced");

    fs::create_directory(saves / "whole.scop.tmp");
    Require(!replace("whole.scop", "third"), "a file was written without a temporary file");
    fs::remove(saves / "whole.scop.tmp");
    Require(ReadNative(saves / "whole.scop") == "the second", "a failure damaged the old file");

#if defined(_WIN32)
    // Another program reads the old file.
    FILE* reader = fopen((saves / "whole.scop").string().c_str(), "rb");
    Require(reader && !replace("whole.scop", "third"), "an open file was replaced");
    fclose(reader);
    Require(ReadNative(saves / "whole.scop") == "the second", "an open file was damaged");
    Require(replace("whole.scop", "third"), "a closed file was not replaced");
#endif
    Require(!fs::exists(saves / "whole.scop.tmp"), "a temporary file is left");
}

void VerifyPathCreatesDirectoriesForBothSeparators(const fs::path& root)
{
    VerifyPath((root.string() + "\\engine\\Mixed/native\\file.txt").c_str());
    Require(fs::is_directory(root / "engine/Mixed/native"), "mixed separators were not split");
    VerifyPath((root.string() + "/converted/by/script.ltx").c_str());
    Require(fs::is_directory(root / "converted/by"), "a converted path was not split");
    Require(!fs::exists(root / "converted/by/script.ltx"), "the file component became a directory");
}

void LogIsCreatedInANewLogDirectory(const fs::path& root)
{
    std::string name = log_name();
    xr_strlwr(name.data());
    Require(fs::is_regular_file(root / "appdata/logs" / name), "the log file is missing");
}

void SaveIsWrittenAndRegistered(const fs::path& root)
{
    WriteEngine("$game_saves$", "Player - quicksave_1.scop", "save");
    Require(ReadNative(root / "appdata/savedgames/player - quicksave_1.scop") == "save",
        "the save has the wrong content on disk");
    const auto* entry = FS.exist("$game_saves$", "player - quicksave_1.scop");
    Require(entry && entry->size_real == 4, "the save was registered with the wrong size");
    Require(ReadEngine("$game_saves$", "Player - quicksave_1.scop") == "save",
        "the save cannot be read back");
}

// Replaces a file through a temporary one.
void RenamedFileReplacesTheOldOne(const fs::path& root)
{
    constexpr LPCSTR final_name = "shaders_cache\\r5\\combine_2_NAA.ps.spv-cache";
    constexpr LPCSTR temporary_name = "shaders_cache\\r5\\combine_2_NAA.ps.spv-cache.tmp";
    for (const std::string_view content : {"first", "second one"})
    {
        WriteEngine("$app_data_root$", temporary_name, content);
        Require(FS.file_rename(EnginePath("$app_data_root$", temporary_name).c_str(),
                    EnginePath("$app_data_root$", final_name).c_str(), true),
            "the cache entry was not renamed");
        Require(ReadEngine("$app_data_root$", final_name) == content,
            "the renamed cache entry cannot be read in the same session");
        Require(!FS.exist("$app_data_root$", temporary_name), "the temporary entry is still registered");
    }
    const fs::path directory = root / "appdata/shaders_cache/r5";
    Require(ReadNative(directory / "combine_2_naa.ps.spv-cache") == "second one",
        "the cache entry has the wrong content on disk");
    Require(std::distance(fs::directory_iterator(directory), {}) == 1, "the temporary file was left on disk");
    Require(!FS.file_rename(EnginePath("$app_data_root$", "missing").c_str(),
                EnginePath("$app_data_root$", "other").c_str(), true),
        "renaming a missing file reported success");
}

void FilesKeepTheirCaseOnDisk(const fs::path& root)
{
    Require(FS.exist("$game_data$", "scripts\\Mixed_Case.script"), "a mixed-case file was not registered");
    FS.file_rename(EnginePath("$game_data$", "scripts\\mixed_case.script").c_str(),
        EnginePath("$game_data$", "scripts\\renamed.script").c_str(), true);
    Require(ReadNative(root / "gamedata/scripts/renamed.script") == "mixed" &&
            !fs::exists(root / "gamedata/scripts/Mixed_Case.script"),
        "a mixed-case file was not renamed");
    Require(ReadEngine("$game_data$", "scripts\\renamed.script") == "mixed",
        "a renamed file cannot be read back");

    FS.file_delete("$game_data$", "scripts\\Deleted.script");
    Require(!fs::exists(root / "gamedata/scripts/Deleted.script"), "a mixed-case file was not deleted");

    FS.dir_delete("$game_data$", "Old_Dir\\", TRUE);
    Require(!fs::exists(root / "gamedata/Old_Dir"), "a directory was not deleted");
}

void IgnoredDirectoryIsNotScanned()
{
    Require(!FS.exist("$game_data$", "ignored\\hidden.script"), ".xrignore had no effect");
}

void AttributesAndAgeUseThePhysicalFile(const fs::path& root)
{
    // cfg_save refuses to write user.ltx when this fails.
    WriteEngine("$app_data_root$", "user.ltx", "config");
    const std::string path = EnginePath("$app_data_root$", "user.ltx");
    Require(SetFileAttributes(path.c_str(), FILE_ATTRIBUTE_READONLY), "cannot make a file read-only");
    Require(GetFileAttributes(path.c_str()) == FILE_ATTRIBUTE_READONLY, "the read-only state is not visible");
    Require(SetFileAttributes(path.c_str(), FILE_ATTRIBUTE_NORMAL), "cannot make a file writable");
    Require(FS.can_modify_file("$app_data_root$", "user.ltx"), "a writable file is reported as read-only");
    Require(FS.can_write_to_alias("$app_data_root$"), "a writable directory is reported as read-only");

    FS.set_file_age(path.c_str(), 1000);
    struct stat info = {};
    Require(stat((root / "appdata/user.ltx").string().c_str(), &info) == 0 && info.st_mtime == 1000,
        "the file age was not changed");
}

// Windows has no permissions for groups and no umask, so it has nothing to check.
void RequirePermissions(const fs::path& path, mode_t expected, const char* message)
{
#if !defined(_WIN32)
    struct stat info = {};
    Require(stat(path.c_str(), &info) == 0, "a written file is missing: " + path.string());
    Require((info.st_mode & 0777) == expected, message);
#endif
}

// The first start of the game writes axr_options.ltx, and the next one reads it.
void WrittenFilesCanBeOpenedAgain(const fs::path& root)
{
    const fs::path options = root / "gamedata/configs/axr_options.ltx";
    const std::string options_name = EnginePath("$game_data$", "configs\\axr_options.ltx");
    const auto save_options = [&](LPCSTR value) {
        CInifile config(options_name.c_str(), FALSE, FALSE, FALSE);
        config.w_string("options", "value", value);
        Require(config.save_as(), "the options were not saved");
    };
    const auto read_options = [&] {
        return std::string(CInifile(options_name.c_str()).r_string("options", "value"));
    };

    const mode_t old_mask = umask(022);
    save_options("first");
    RequirePermissions(options, 0644, "the options have the wrong permissions");
    Require(read_options() == "first", "the options cannot be read back");
    save_options("second");
    Require(read_options() == "second", "the options cannot be replaced");

    const std::string exclusive_name = EnginePath("$app_data_root$", "exclusive.txt");
    for (const mode_t mask : {022, 077})
    {
        umask(mask);
        fs::remove(root / "appdata/exclusive.txt");
        IWriter* writer = FS.w_open_ex(exclusive_name.c_str());
        Require(writer && writer->valid(), "cannot write an exclusive file");
        writer->w("text", 4);
        FS.w_close(writer);
        RequirePermissions(root / "appdata/exclusive.txt", 0666 & ~mask, "the umask was not respected");
        Require(ReadEngine("$app_data_root$", "exclusive.txt") == "text", "an exclusive file cannot be read back");
    }
    umask(old_mask);

#if !defined(_WIN32)
    // Root opens every file, so there is nothing to repair.
    if (geteuid() == 0)
        return;
    fs::permissions(options, fs::perms::none);
    Require(read_options() == "second", "a file of an earlier build cannot be read");
    fs::permissions(options, fs::perms::none);
    save_options("third");
    Require(read_options() == "third", "a file of an earlier build cannot be replaced");
    // The user has removed only the right to read.
    fs::permissions(options, fs::perms::owner_write);
    constexpr LPCSTR changed = "permissions that the user has chosen were changed";
    Require(open_file(options.c_str(), O_RDONLY) < 0, changed);
    RequirePermissions(options, 0200, changed);
    fs::permissions(options, fs::perms::owner_read | fs::perms::owner_write);
#endif
}

// update_path gives scripts this form, except in the R4 executables.
std::string ScriptPath(LPCSTR alias, LPCSTR name)
{
    std::string path = EnginePath(alias, name);
    std::ranges::replace(path, '\\', '/');
    return path;
}

void SaveOption(const std::string& name, LPCSTR value)
{
    CInifile config(name.c_str(), FALSE, FALSE, FALSE);
    config.w_string("options", "value", value);
    Require(config.save_as(), "cannot save " + name);
}

std::string ReadOption(const std::string& name)
{
    CInifile config(name.c_str());
    Require(config.line_exist("options", "value"), "cannot find the option in " + name);
    return config.r_string("options", "value");
}

// The menu saves an option through one spelling of the path, and the engine
// reads it through the other one.
void SavedOptionIsReadThroughEverySpelling(const fs::path& root)
{
    const fs::path disk = root / "gamedata/configs/spelling.ltx";
    const std::string engine = EnginePath("$game_data$", "configs\\spelling.ltx");
    const std::string script = ScriptPath("$game_data$", "configs\\spelling.ltx");
    const std::string spellings[] = {engine, script,
        EnginePath("$game_data$", "configs\\\\spelling.ltx"), ScriptPath("$game_data$", "configs\\.\\spelling.ltx"),
        EnginePath("$game_data$", "Configs\\Spelling.ltx")};

    SaveOption(engine, "start");
    int number = 0;
    for (const std::string& saved : {engine, script})
        for (const std::string& read : spellings)
        {
            // Two reads: the second one comes from the cache.
            const std::string old_value = ReadOption(engine);
            Require(ReadOption(script) == old_value, "two spellings give different options");
            const std::string value = "longer_value_" + std::to_string(++number);
            SaveOption(saved, value.c_str());
            Require(ReadNative(disk).find(value) != std::string::npos, "the option is not in the file");
            // The locator finds a doubled separator or "./" only through the cache.
            ReadOption(engine);
            Require(ReadOption(read) == value, "saved through " + saved + ", but an old option was read through " + read);
        }

    CInifile::InvalidateCache(script.c_str());
    WriteNative(disk, "[options]\nvalue = disk\n");
    Require(ReadOption(engine) == "disk", "the cache was not cleared through the other spelling");
}

void FilesAreFoundThroughBothSeparators(const fs::path& root)
{
    const std::string engine = EnginePath("$app_data_root$", "both\\separators.txt");
    const std::string script = ScriptPath("$app_data_root$", "both\\separators.txt");
    const auto write = [](const std::string& name, std::string_view text) {
        IWriter* writer = FS.w_open(name.c_str());
        Require(writer && writer->valid(), "cannot write " + name);
        writer->w(text.data(), static_cast<u32>(text.size()));
        FS.w_close(writer);
    };

    write(engine, "one");
    Require(FS.exist(script.c_str()), "a script cannot find a file of the engine");
    write(script, "three");
    Require(FS.file_length(engine.c_str()) == 5, "the engine has the old size of a file that a script wrote");
    Require(ReadEngine("$app_data_root$", "both\\separators.txt") == "three", "the engine reads an old file");

    const auto count = [](const std::string& directory) {
        FS_FileSet files;
        FS.file_list(files, directory.c_str(), FS_ListFiles, "*.txt");
        return files.size();
    };
    Require(count(EnginePath("$app_data_root$", "both\\")) == 1, "the file is listed more than once");
    Require(count(ScriptPath("$app_data_root$", "both\\")) == 1, "a script cannot list the directory");

    FS.file_delete(script.c_str());
    Require(!FS.exist(engine.c_str()) && !fs::exists(root / "appdata/both/separators.txt"),
        "a file that a script deleted is still registered");
}

// DLTX looks for mod_<name>_*.ltx beside the file.
void ModFilesApplyThroughBothSeparators()
{
    for (const std::string& name : {EnginePath("$game_data$", "configs\\modded.ltx"),
             ScriptPath("$game_data$", "configs\\modded.ltx")})
    {
        CInifile::InvalidateCache();
        Require(ReadOption(name) == "mod", "a mod file has no effect on " + name);
    }
}
} // namespace core_path_tests

int CorePathTests(int, char**)
{
    using namespace core_path_tests;

    const fs::path root = fs::temp_directory_path() /
        ("Xray Core Paths " + std::to_string(std::chrono::system_clock::now().time_since_epoch().count()));
    Require(fs::create_directory(root), "cannot create a temporary directory");
    fs::current_path(root);

    WriteNative(root / "fsgame.ltx",
        "$game_data$ = true| true| $fs_root$| gamedata\\\n"
        "$app_data_root$ = true| false| $fs_root$| appdata\\\n"
        "$logs$ = true| false| $app_data_root$| logs\\\n"
        "$game_saves$ = true| false| $app_data_root$| savedgames\\\n");
    WriteNative("gamedata/scripts/Mixed_Case.script", "mixed");
    WriteNative("gamedata/scripts/Deleted.script", "deleted");
    WriteNative("gamedata/Old_Dir/Nested/File.txt", "old");
    WriteNative("gamedata/ignored/.xrignore", "");
    WriteNative("gamedata/ignored/hidden.script", "hidden");
    WriteNative("gamedata/configs/modded.ltx", "[options]\nvalue = base\n");
    WriteNative("gamedata/configs/mod_modded_test.ltx", "![options]\nvalue = mod\n");

    Core._initialize("CorePathTests", nullptr, TRUE, "fsgame.ltx");

#if !defined(_WIN32)
    CopyingALineStaysInTheMapping();
    ReadersStayInTheMapping();
#endif
    VerifyPathCreatesDirectoriesForBothSeparators(root);
    LogIsCreatedInANewLogDirectory(root);
    SaveIsWrittenAndRegistered(root);
    RenamedFileReplacesTheOldOne(root);
    AFileIsReplacedAsAWhole(root);
    FilesKeepTheirCaseOnDisk(root);
    IgnoredDirectoryIsNotScanned();
    AttributesAndAgeUseThePhysicalFile(root);
    WrittenFilesCanBeOpenedAgain(root);
    SavedOptionIsReadThroughEverySpelling(root);
    FilesAreFoundThroughBothSeparators(root);
    ModFilesApplyThroughBothSeparators();
    RequireNoBackslashNames(root);

    CloseLog(); // Windows does not remove open files.
    fs::current_path("/");
    fs::remove_all(root);
    std::cout << "core path tests passed" << std::endl;
    // Engine teardown is not part of this test.
    std::_Exit(EXIT_SUCCESS);
}
