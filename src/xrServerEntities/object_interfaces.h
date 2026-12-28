////////////////////////////////////////////////////////////////////////////
//	Module 		: object_interfaces.h
//	Created 	: 05.01.2003
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife interfaces
////////////////////////////////////////////////////////////////////////////

#pragma once

class NET_Packet;

class IPureDestroyableObject
{
public:
	virtual ~IPureDestroyableObject() = 0;
	virtual void destroy() = 0;
};

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
IC IPureDestroyableObject::~IPureDestroyableObject()
{
}
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif

template <typename _storage_type>
class IPureLoadableObject
{
public:
	virtual ~IPureLoadableObject() = 0;
	virtual void load(_storage_type& storage) = 0;
};

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
template <typename _storage_type>
IC IPureLoadableObject<_storage_type>::~IPureLoadableObject()
{
}
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif

template <typename _storage_type>
class IPureSavableObject
{
public:
	virtual ~IPureSavableObject() = 0;
	virtual void save(_storage_type& storage) = 0;
};

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
template <typename _storage_type>
IC IPureSavableObject<_storage_type>::~IPureSavableObject()
{
}
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif

template <typename _storage_type_load, typename _storage_type_save>
class IPureSerializeObject : public IPureLoadableObject<_storage_type_load>,
                             public IPureSavableObject<_storage_type_save>
{
public:
	virtual ~IPureSerializeObject() = 0;
};

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
template <typename _storage_type_load, typename _storage_type_save>
IC IPureSerializeObject<_storage_type_load, _storage_type_save>::~IPureSerializeObject()
{
}
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif

class IPureServerObject : public IPureSerializeObject<IReader, IWriter>
{
public:
	virtual ~IPureServerObject() = 0;
	virtual void STATE_Write(NET_Packet& tNetPacket) = 0;
	virtual void STATE_Read(NET_Packet& tNetPacket, u16 size) = 0;
	virtual void UPDATE_Write(NET_Packet& tNetPacket) = 0;
	virtual void UPDATE_Read(NET_Packet& tNetPacket) = 0;
};

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
IC IPureServerObject::~IPureServerObject()
{
}
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif

class IPureSchedulableObject
{
public:
	virtual ~IPureSchedulableObject() = 0;
	virtual void update() = 0;
};

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
IC IPureSchedulableObject::~IPureSchedulableObject()
{
}
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif
