module;
#include "xrPrelude.h"
#include "macros/vulkan.h"
export module xr.r5.pure2;
import std.compat;
export import xr.third.vulkan;
export extern "C++"
{
#include "Layers/xrRenderPC_R5/R5LightWorld.h"
#include "Layers/xrRenderPC_R5/R5ShaderProgram.h"
#include "Layers/xrRenderPC_R5/R5SpirvMetadata.h"
#include "Layers/xrRenderPC_R5/R5ProgramLayout.h"
#include "Layers/xrRenderPC_R5/R5RenderGraph.h"
#include "Layers/xrRenderPC_R5/R5RenderGraphShaderContract.h"
#include "Layers/xrRenderPC_R5/R5RenderGraphShaderCompiler.h"
#include "Layers/xrRenderPC_R5/R5RenderGraphLayout.h"
#include "Layers/xrRenderPC_R5/R5RenderGraphResources.h"
#include "Layers/xrRenderPC_R5/R5ShaderProgramProvider.h"
#include "xrShaderCompiler/ShaderCompiler.h"
#include "Layers/xrRenderPC_R5/R5ShaderSourceProvider.h"
#include "Layers/xrRenderPC_R5/R5ShaderCache.h"
#include "Layers/xrRenderPC_R5/R5LightingShaderCorpus.h"
#include "Layers/xrRenderPC_R5/R5PipelineCacheFile.h"
}
