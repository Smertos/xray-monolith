module;
#include "xrModules.h"
#include <alloca.h>
#include <dirent.h>
#include <fcntl.h>
#include <glob.h>
#include <locale.h>
#include <pthread.h>
#include <sched.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <utime.h>
export module xr.core;
export import std.compat;
export import xr.third.fastdelegate;
export extern "C++"
{
#include "xrCore/stdafx.h"
#include "xrCore/xrCore.h"
#include "xrCore/xrCore_platform_posix.h"
#include "xrCore/xrDebug.h"
#include "xrCore/xrDebug_macros.h"
#include "xrCore/vector.h"
#include "xrCore/_types.h"
#include "xrCore/cpuid.h"
#include "xrCore/_math.h"
#include "xrCore/_bitwise.h"
#include "xrCore/_std_extensions.h"
#include "xrCore/_random.h"
#include "xrCore/_color.h"
#include "xrCore/_vector3d.h"
#include "xrCore/_vector2.h"
#include "xrCore/_vector4.h"
#include "xrCore/_matrix.h"
#include "xrCore/_matrix33.h"
#include "xrCore/_quaternion.h"
#include "xrCore/_rect.h"
#include "xrCore/_fbox.h"
#include "xrCore/_fbox2.h"
#include "xrCore/_obb.h"
#include "xrCore/_sphere.h"
#include "xrCore/_cylinder.h"
#include "xrCore/_compressed_normal.h"
#include "xrCore/_plane.h"
#include "xrCore/_plane2.h"
#include "xrCore/_flags.h"
#include "xrCore/clsid.h"
#include "xrCore/_noncopyable.h"
#include "xrCore/xrSyncronize.h"
#include "xrCore/xrMemory_pso.h"
#include "xrCore/xrMEMORY_POOL.h"
#include "xrCore/xrMemory.h"
#include "xrCore/_stl_extensions.h"
#include "xrCore/_type_traits.h"
#include "xrCore/FixedVector.h"
#include "xrCore/buffer_vector.h"
#include "xrCore/buffer_vector_inline.h"
#include "xrCore/_thread_types.h"
#include "xrCore/xrsharedmem.h"
#include "xrCore/xrstring.h"
#include "xrCore/xr_shared.h"
#include "xrCore/string_concatenations.h"
#include "xrCore/FS.h"
#include "xrCore/log.h"
#include "xrCore/xr_trims.h"
#include "xrCore/xr_ini.h"
#include "xrCore/LocatorAPI.h"
#include "xrCore/LocatorAPI_defs.h"
#include "xrCore/FileSystem.h"
#include "xrCore/FTimer.h"
#include "xrCore/intrusive_ptr.h"
#include "xrCore/client_id.h"
#include "xrCore/net_utils.h"
#include "xrCore/lzhuf.h"
#include "xrCore/FS_internal.h"
#include "xrCore/stream_reader.h"
#include "xrCore/stream_reader_inline.h"
#include "xrCore/file_stream_reader.h"
#include "xrCore/Lock.hpp"
#include "xrCore/ScopeLock.hpp"
#include "xrCore/xrPool.h"
#include "xrCore/mezz_stringbuffer.h"
#include "xrCore/os_clipboard.h"
#include "xrCore/FS_impl.h"
#include "xrCore/_vector3d_ext.h"
#include "xrCore/xrCore_platform.h"
}

#ifdef XR_COMMON_TEMPLATES
extern "C++"
{
template class std::vector<unsigned int, xalloc<unsigned int>>;
template class std::vector<unsigned short, xalloc<unsigned short>>;
template class std::vector<int, xalloc<int>>;
template class std::vector<float, xalloc<float>>;
template class std::vector<shared_str, xalloc<shared_str>>;
template class std::vector<xr_string, xalloc<xr_string>>;
template class std::vector<_vector3<float>, xalloc<_vector3<float>>>;
template class std::vector<unsigned int>;
template class std::vector<std::byte>;
template class std::vector<std::string>;
template class xr_vector<unsigned int>;
template class std::basic_string<char, std::char_traits<char>, xalloc<char>>;
template class std::basic_string<char>;
template class _matrix<float>;
}
#endif
