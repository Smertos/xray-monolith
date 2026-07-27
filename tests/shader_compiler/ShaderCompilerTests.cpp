#include "ShaderCompiler.h"

#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
using xray::shader::CompileRequest;
using xray::shader::CompileResult;
using xray::shader::DxcCompiler;
using xray::shader::IncludeResolver;
using xray::shader::SourceDependency;

class MemoryResolver final : public IncludeResolver
{
public:
    bool load(std::string_view identity, std::vector<std::byte>& bytes) override
    {
        requests.emplace_back(identity);
        const auto found = files.find(std::string(identity));
        if (found == files.end())
            return false;

        const std::string& source = found->second;
        bytes.assign(reinterpret_cast<const std::byte*>(source.data()),
            reinterpret_cast<const std::byte*>(source.data() + source.size()));
        return true;
    }

    std::unordered_map<std::string, std::string> files;
    std::vector<std::string> requests;
};

bool expect(bool condition, const char* message)
{
    if (!condition)
        std::cerr << "FAIL: " << message << '\n';
    return condition;
}

std::vector<std::byte> source_bytes(std::string_view source)
{
    return { reinterpret_cast<const std::byte*>(source.data()),
        reinterpret_cast<const std::byte*>(source.data() + source.size()) };
}

CompileRequest vertex_request(std::string_view source)
{
    CompileRequest request;
    request.source_name = "probe.vs";
    request.source = source_bytes(source);
    request.arguments = {
        L"-T", L"vs_6_0",
        L"-E", L"main",
        L"-spirv",
        L"-fspv-target-env=vulkan1.3",
    };
    return request;
}

bool compiles_spirv()
{
    DxcCompiler compiler;
    MemoryResolver resolver;
    const CompileResult result = compiler.compile(vertex_request(
        "float4 main(float3 position : POSITION) : SV_Position "
        "{ return float4(position, 1.0); }"), resolver);

    std::uint32_t magic = 0;
    if (result.object.size() >= sizeof(magic))
        std::memcpy(&magic, result.object.data(), sizeof(magic));

    return expect(result.succeeded(), "valid HLSL must compile") &&
        expect(result.object.size() >= sizeof(std::uint32_t), "SPIR-V payload must not be empty") &&
        expect(magic == 0x07230203u, "compiled object must have the SPIR-V magic") &&
        expect(!compiler.identity().empty(), "compiler identity must be reported");
}

bool resolves_includes_and_reports_dependencies()
{
    DxcCompiler compiler;
    MemoryResolver resolver;
    resolver.files.emplace("shared.h",
        "float4 make_position(float3 value) { return float4(value, 1.0); }");

    const CompileResult result = compiler.compile(vertex_request(
        "#include \"shared.h\"\n"
        "float4 main(float3 position : POSITION) : SV_Position "
        "{ return make_position(position); }"), resolver);
    if (!result.succeeded())
    {
        std::cerr << result.diagnostics;
        for (const std::string& request : resolver.requests)
            std::cerr << "include request: " << request << '\n';
    }

    return expect(result.succeeded(), "HLSL using a supplied include must compile") &&
        expect(resolver.requests == std::vector<std::string>{ "shared.h" },
            "include resolver must receive the requested identity") &&
        expect(result.dependencies == std::vector<SourceDependency>{
            { "shared.h", source_bytes(resolver.files.at("shared.h")) } },
            "compile result must retain the resolved include closure");
}

bool reports_compile_failures()
{
    DxcCompiler compiler;
    MemoryResolver resolver;
    const CompileResult result = compiler.compile(vertex_request(
        "float4 main(float3 position : POSITION) : SV_Position "
        "{ return definitely_not_valid_hlsl; }"), resolver);

    return expect(!result.succeeded(), "invalid HLSL must fail") &&
        expect(!result.diagnostics.empty(), "compile failure must include DXC diagnostics") &&
        expect(result.object.empty(), "compile failure must not return an object");
}
}

int main()
{
    const bool passed =
        compiles_spirv() &&
        resolves_includes_and_reports_dependencies() &&
        reports_compile_failures();
    if (!passed)
        return EXIT_FAILURE;

    std::cout << "shader compiler tests passed\n";
    return EXIT_SUCCESS;
}
