#ifdef XR_MODULES
#include "xrModules.h"
import std.compat;
import xr.core;
import xr.game.base12;
import xr.game.base18;
import xr.game.main.leaf31;
#endif
#ifndef XR_MODULES
#include "stdafx.h"

#include "NET_Client.h"
#include "NET_Server.h"
#endif

XRNETSERVER_API Flags32 psNET_Flags = {0};
XRNETSERVER_API int psNET_ClientUpdate = 30;
XRNETSERVER_API int psNET_ClientPending = 2;
XRNETSERVER_API char psNET_Name[32] = "Player";
XRNETSERVER_API BOOL psNET_direct_connect = FALSE;

int get_psNET_ClientUpdate()
{
	return psNET_ClientUpdate;
}

INetQueue::INetQueue()
{
	unused.reserve(16);
	for (u32 i = 0; i < 16; ++i)
		unused.push_back(xr_new<NET_Packet>());
}

INetQueue::~INetQueue()
{
	cs.Enter();
	for (NET_Packet* packet : ready)
		xr_delete(packet);
	for (NET_Packet* packet : unused)
		xr_delete(packet);
	cs.Leave();
}

NET_Packet* INetQueue::Create()
{
	NET_Packet* packet = nullptr;
	if (unused.empty())
		packet = xr_new<NET_Packet>();
	else
	{
		packet = unused.back();
		unused.pop_back();
	}
	packet->B.count = 0;
	packet->r_pos = 0;
	ready.push_back(packet);
	return packet;
}

NET_Packet* INetQueue::Create(const NET_Packet& other)
{
	cs.Enter();
	NET_Packet* packet = Create();
	CopyMemory(packet, &other, sizeof(other));
	cs.Leave();
	return packet;
}

NET_Packet* INetQueue::Retreive()
{
	return ready.empty() ? nullptr : ready.front();
}

void INetQueue::Release()
{
	VERIFY(!ready.empty());
	NET_Packet* packet = ready.front();
	ready.pop_front();
	packet->B.count = 0;
	packet->r_pos = 0;
	unused.push_back(packet);
}

IPureClient::IPureClient(CTimer* timer) : net_Statistic(timer)
{
	NET = nullptr;
	net_Address_device = nullptr;
	net_Address_server = nullptr;
	device_timer = timer;
	net_Connected = EnmConnectionFails;
	net_Syncronised = FALSE;
	net_Disconnected = TRUE;
	net_Time_LastUpdate = 0;
	net_TimeDelta = 0;
	net_TimeDelta_Calculated = 0;
	net_TimeDelta_User = 0;
	net_ClientID.set(0);
}

IPureClient::~IPureClient() = default;

BOOL IPureClient::Connect(LPCSTR server_name)
{
	if (psNET_direct_connect)
	{
		net_Disconnected = FALSE;
		net_TimeDelta = 0;
		return TRUE;
	}

	Msg("! Native Linux networking is unavailable; refusing connection to [%s]",
		server_name ? server_name : "");
	net_Connected = EnmConnectionFails;
	net_Disconnected = TRUE;
	return FALSE;
}

void IPureClient::Disconnect()
{
	net_Connected = EnmConnectionFails;
	net_Syncronised = FALSE;
	net_Disconnected = TRUE;
}

HRESULT IPureClient::net_Handler(u32, PVOID)
{
	return S_OK;
}

void IPureClient::OnMessage(void* data, u32 size)
{
	net_Queue.Lock();
	NET_Packet* packet = net_Queue.Create();
	packet->construct(data, size);
	packet->timeReceive = timeServer_Async();
	u16 type;
	packet->r_begin(type);
	net_Queue.Unlock();
}

void IPureClient::timeServer_Correct(u32 server_time, u32 client_time)
{
	net_TimeDelta = static_cast<s32>(server_time - client_time);
}

void IPureClient::SendTo_LL(void*, u32, u32, u32)
{
}

void IPureClient::_SendTo_LL(const void* data, u32 size, u32 flags, u32 timeout)
{
	SendTo_LL(const_cast<void*>(data), size, flags, timeout);
}

void IPureClient::_Recieve(const void* data, u32 data_size, u32)
{
	OnMessage(const_cast<void*>(data), data_size);
}

void IPureClient::Send(NET_Packet& packet, u32 flags, u32 timeout)
{
	SendPacket(packet.B.data, packet.B.count, flags, timeout);
}

void IPureClient::Flush_Send_Buffer()
{
	FlushSendBuffer(0);
}

BOOL IPureClient::net_HasBandwidth()
{
	return TRUE;
}

void IPureClient::UpdateStatistic()
{
}

void IPureClient::Sync_Thread()
{
}

void IPureClient::Sync_Average()
{
}

void IPureClient::net_Syncronize()
{
	net_Syncronised = TRUE;
}

void IPureClient::ClearStatistic()
{
	net_Statistic.Clear();
}

BOOL IPureClient::net_IsSyncronised()
{
	return net_Syncronised;
}

bool IPureClient::GetServerAddress(ip_address& address, DWORD* port)
{
	address.m_data.data = 0;
	if (port)
		*port = 0;
	return false;
}
