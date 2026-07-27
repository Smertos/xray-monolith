#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace xray::shader
{
struct SourceDependency
{
    std::string identity;
    std::vector<std::byte> source;

    bool operator==(const SourceDependency&) const = default;
};

class IncludeResolver
{
public:
    virtual ~IncludeResolver() = default;
    virtual bool load(std::string_view identity, std::vector<std::byte>& bytes) = 0;
};

struct CompileRequest
{
    std::string source_name;
    std::vector<std::byte> source;
    std::vector<std::wstring> arguments;
};

enum class CompileStatus
{
    Success,
    CompilerUnavailable,
    InvalidRequest,
    Failed,
};

struct CompileResult
{
    CompileStatus status = CompileStatus::CompilerUnavailable;
    std::vector<std::byte> object;
    std::string diagnostics;
    std::vector<SourceDependency> dependencies;

    bool succeeded() const noexcept { return status == CompileStatus::Success; }
};

class DxcCompiler final
{
public:
    DxcCompiler() noexcept;
    ~DxcCompiler();

    DxcCompiler(const DxcCompiler&) = delete;
    DxcCompiler& operator=(const DxcCompiler&) = delete;
    DxcCompiler(DxcCompiler&&) noexcept;
    DxcCompiler& operator=(DxcCompiler&&) noexcept;

    bool available() const noexcept;
    std::string_view identity() const noexcept;
    CompileResult compile(const CompileRequest& request, IncludeResolver& resolver) const noexcept;

private:
    struct Impl;
    Impl* impl_ = nullptr;
};
}
