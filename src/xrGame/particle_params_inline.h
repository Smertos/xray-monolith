////////////////////////////////////////////////////////////////////////////
//	Module 		: particle_params_inline.h
//	Created 	: 30.09.2003
//  Modified 	: 29.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Particle parameters class inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
IC CParticleParams::CParticleParams(const Fvector& tPositionOffset, const Fvector& tAnglesOffset,
                                    const Fvector& tVelocity)
{
	m_tParticlePosition = tPositionOffset;
	m_tParticleAngles = tAnglesOffset;
	m_tParticleVelocity = tVelocity;
}

IC void CParticleParams::initialize()
{
}
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif
