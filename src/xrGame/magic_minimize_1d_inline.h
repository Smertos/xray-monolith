#pragma once

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
inline int& Minimize1D::MaxLevel()
{
	return m_iMaxLevel;
}

inline int& Minimize1D::MaxBracket()
{
	return m_iMaxBracket;
}

inline void*& Minimize1D::UserData()
{
	return m_pvUserData;
}
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif
