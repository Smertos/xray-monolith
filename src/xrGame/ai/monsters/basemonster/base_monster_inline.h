#pragma once

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
IC void CBaseMonster::set_custom_panic_threshold(float value)
{
	m_panic_threshold = value;
}

IC void CBaseMonster::set_default_panic_threshold()
{
	m_panic_threshold = m_default_panic_threshold;
}
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif
