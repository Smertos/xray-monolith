#ifndef CRYPTO_INCLUDED
#define CRYPTO_INCLUDED

#ifndef XR_MODULES
#include "../../xrCore/xrCore.h"
#endif
#include "xr_dsa.h"
#include "xr_sha.h"

namespace crypto
{

CRYPTO_API	void		xr_crypto_init			();

} //namespace crypto

#endif