#ifdef XR_MODULES
#include <dlfcn.h>
#include <locale.h>
#include <string.h>
#include <wchar.h>
#include "xrPrelude.h"
import std.compat;
import xr.r5.pure2;
#endif
#if defined(_WIN32) && !defined(XRAY_PORTABLE_WINDOWS)
#include <windows.h>
#endif

#include <dxc/dxcapi.h>

#ifndef XR_MODULES
#include "ShaderCompiler.h"
#endif

#include <algorithm>
#include <atomic>
#include <cstring>
#include <limits>
#include <new>
#include <utility>

namespace xray::shader
{
namespace
{
constexpr GUID IidDxcBlob = {
    0x8ba5fb08, 0x5195, 0x40e2, { 0xac, 0x58, 0x0d, 0x98, 0x9c, 0x3a, 0x01, 0x02 }
};
constexpr GUID IidDxcBlobUtf8 = {
    0x3da636c9, 0xba71, 0x4024, { 0xa3, 0x01, 0x30, 0xcb, 0xf1, 0x25, 0x30, 0x5b }
};
constexpr GUID IidDxcCompiler3 = {
    0x228b4687, 0x5a6a, 0x4730, { 0x90, 0x0c, 0x97, 0x02, 0xb2, 0x20, 0x3f, 0x54 }
};
constexpr GUID IidDxcIncludeHandler = {
    0x7f61fc7d, 0x950d, 0x467f, { 0xb3, 0xe3, 0x3c, 0x02, 0xfb, 0x49, 0x18, 0x7c }
};
constexpr GUID IidDxcResult = {
    0x58346cda, 0xdde7, 0x4497, { 0x94, 0x61, 0x6f, 0x87, 0xaf, 0x5e, 0x06, 0x59 }
};
constexpr GUID IidDxcUtils = {
    0x4605c4cb, 0x2019, 0x492a, { 0xad, 0xa4, 0x65, 0xf2, 0x0b, 0xb7, 0xd6, 0x7f }
};
constexpr GUID IidUnknown = {
    0x00000000, 0x0000, 0x0000, { 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 }
};

bool same_guid(REFIID left, REFIID right) noexcept
{
    return std::memcmp(&left, &right, sizeof(GUID)) == 0;
}

template <typename T>
class DxcPtr
{
public:
    DxcPtr() = default;
    explicit DxcPtr(T* value) noexcept : value_(value) {}
    ~DxcPtr() { reset(); }

    DxcPtr(const DxcPtr&) = delete;
    DxcPtr& operator=(const DxcPtr&) = delete;

    DxcPtr(DxcPtr&& other) noexcept : value_(std::exchange(other.value_, nullptr)) {}
    DxcPtr& operator=(DxcPtr&& other) noexcept
    {
        if (this != &other)
        {
            reset();
            value_ = std::exchange(other.value_, nullptr);
        }
        return *this;
    }

    T* get() const noexcept { return value_; }
    T** put() noexcept
    {
        reset();
        return &value_;
    }
    T* operator->() const noexcept { return value_; }

    void reset(T* value = nullptr) noexcept
    {
        if (value_)
            value_->Release();
        value_ = value;
    }

private:
    T* value_ = nullptr;
};

std::string narrow_ascii(LPCWSTR value)
{
    std::string result;
    if (!value)
        return result;

    while (*value)
    {
        const auto character = static_cast<unsigned long>(*value++);
        result.push_back(character <= 0x7f ? static_cast<char>(character) : '?');
    }
    return result;
}

std::string normalize_include_identity(std::string identity)
{
    std::replace(identity.begin(), identity.end(), '\\', '/');
    while (identity.starts_with("./"))
        identity.erase(0, 2);
    return identity;
}

class ResolverIncludeHandler final : public IDxcIncludeHandler
{
public:
    ResolverIncludeHandler(IDxcUtils& utils, IncludeResolver& resolver)
        : utils_(utils), resolver_(resolver)
    {
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) override
    {
        if (!object)
            return E_POINTER;
        *object = nullptr;
        if (!same_guid(iid, IidUnknown) && !same_guid(iid, IidDxcIncludeHandler))
            return E_NOINTERFACE;

        *object = static_cast<IDxcIncludeHandler*>(this);
        AddRef();
        return S_OK;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG remaining = --references_;
        if (remaining == 0)
            delete this;
        return remaining;
    }

    HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR filename, IDxcBlob** source) override
    {
        if (!source)
            return E_POINTER;
        *source = nullptr;

        const std::string identity = normalize_include_identity(narrow_ascii(filename));
        std::vector<std::byte> bytes;
        if (!resolver_.load(identity, bytes))
            return E_FAIL;
        if (bytes.size() > std::numeric_limits<UINT32>::max())
            return E_INVALIDARG;

        dependencies_.push_back({ identity, bytes });
        DxcPtr<IDxcBlobEncoding> blob;
        const HRESULT result = utils_.CreateBlob(bytes.data(), static_cast<UINT32>(bytes.size()),
            DXC_CP_UTF8, blob.put());
        if (FAILED(result))
            return result;

        *source = blob.get();
        (*source)->AddRef();
        return S_OK;
    }

    std::vector<SourceDependency> take_dependencies() noexcept
    {
        return std::move(dependencies_);
    }

private:
    std::atomic<ULONG> references_{ 1 };
    IDxcUtils& utils_;
    IncludeResolver& resolver_;
    std::vector<SourceDependency> dependencies_;
};

std::vector<std::byte> copy_blob(IDxcBlob& blob)
{
    const auto* begin = static_cast<const std::byte*>(blob.GetBufferPointer());
    return { begin, begin + blob.GetBufferSize() };
}
}

struct DxcCompiler::Impl
{
    DxcPtr<IDxcUtils> utils;
    DxcPtr<IDxcCompiler3> compiler;
};

DxcCompiler::DxcCompiler() noexcept
{
    Impl* candidate = new (std::nothrow) Impl;
    if (!candidate)
        return;

    if (FAILED(DxcCreateInstance(CLSID_DxcUtils, IidDxcUtils,
            reinterpret_cast<void**>(candidate->utils.put()))) ||
        FAILED(DxcCreateInstance(CLSID_DxcCompiler, IidDxcCompiler3,
            reinterpret_cast<void**>(candidate->compiler.put()))))
    {
        delete candidate;
        return;
    }

    impl_ = candidate;
}

DxcCompiler::~DxcCompiler()
{
    delete impl_;
}

DxcCompiler::DxcCompiler(DxcCompiler&& other) noexcept
    : impl_(std::exchange(other.impl_, nullptr))
{
}

DxcCompiler& DxcCompiler::operator=(DxcCompiler&& other) noexcept
{
    if (this != &other)
    {
        delete impl_;
        impl_ = std::exchange(other.impl_, nullptr);
    }
    return *this;
}

bool DxcCompiler::available() const noexcept
{
    return impl_ && impl_->utils.get() && impl_->compiler.get();
}

std::string_view DxcCompiler::identity() const noexcept
{
    return available() ? XRAY_DXC_IDENTITY : std::string_view{};
}

CompileResult DxcCompiler::compile(const CompileRequest& request, IncludeResolver& resolver) const noexcept
{
    CompileResult output;
    if (!available())
        return output;
    if (request.source.empty() || request.source.size() > std::numeric_limits<UINT32>::max() ||
        request.arguments.size() > std::numeric_limits<UINT32>::max())
    {
        output.status = CompileStatus::InvalidRequest;
        return output;
    }

    try
    {
        std::vector<LPCWSTR> arguments;
        arguments.reserve(request.arguments.size());
        for (const std::wstring& argument : request.arguments)
            arguments.push_back(argument.c_str());

        DxcBuffer source = {
            request.source.data(),
            request.source.size(),
            DXC_CP_UTF8,
        };
        DxcPtr<ResolverIncludeHandler> includes(
            new ResolverIncludeHandler(*impl_->utils.get(), resolver));
        DxcPtr<IDxcResult> result;
        const HRESULT invoked = impl_->compiler->Compile(&source, arguments.data(),
            static_cast<UINT32>(arguments.size()), includes.get(), IidDxcResult,
            reinterpret_cast<void**>(result.put()));
        output.dependencies = includes->take_dependencies();
        if (FAILED(invoked) || !result.get())
        {
            output.status = CompileStatus::Failed;
            return output;
        }

        DxcPtr<IDxcBlobUtf8> errors;
        if (SUCCEEDED(result->GetOutput(DXC_OUT_ERRORS, IidDxcBlobUtf8,
                reinterpret_cast<void**>(errors.put()), nullptr)) &&
            errors.get() && errors->GetStringLength() > 0)
        {
            output.diagnostics.assign(errors->GetStringPointer(), errors->GetStringLength());
        }

        HRESULT compile_status = E_FAIL;
        if (FAILED(result->GetStatus(&compile_status)) || FAILED(compile_status))
        {
            output.status = CompileStatus::Failed;
            return output;
        }

        DxcPtr<IDxcBlob> object;
        if (FAILED(result->GetOutput(DXC_OUT_OBJECT, IidDxcBlob,
                reinterpret_cast<void**>(object.put()), nullptr)) ||
            !object.get())
        {
            output.status = CompileStatus::Failed;
            return output;
        }

        output.object = copy_blob(*object.get());
        output.status = CompileStatus::Success;
        return output;
    }
    catch (...)
    {
        output.status = CompileStatus::Failed;
        output.object.clear();
        return output;
    }
}
}
