#pragma once

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
IC CTradeParameters& CInventoryOwner::trade_parameters() const
{
	VERIFY(m_trade_parameters);
	return (*m_trade_parameters);
}
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif
