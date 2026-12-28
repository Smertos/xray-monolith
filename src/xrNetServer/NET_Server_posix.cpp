#ifdef XR_MODULES
#include "xrModules.h"
import std.compat;
import xr.core;
import xr.game.base18;
import xr.game.main.leaf31;
#endif
#ifndef XR_MODULES
#include "stdafx.h"

#include "NET_Server.h"
#endif

XRNETSERVER_API int psNET_ServerUpdate = 30;
XRNETSERVER_API int psNET_ServerPending = 3;
XRNETSERVER_API ClientID BroadcastCID(0xffffffff);

int get_psNET_ServerUpdate()
{
	return psNET_ServerUpdate;
}

void ip_address::set(LPCSTR source)
{
	u32 parts[4] = {};
	if (!source || sscanf(source, "%u.%u.%u.%u", &parts[0], &parts[1], &parts[2], &parts[3]) != 4)
	{
		m_data.data = 0;
		return;
	}
	m_data.a1 = static_cast<u8>(parts[0]);
	m_data.a2 = static_cast<u8>(parts[1]);
	m_data.a3 = static_cast<u8>(parts[2]);
	m_data.a4 = static_cast<u8>(parts[3]);
}

xr_string ip_address::to_string() const
{
	string64 result;
	xr_sprintf(result, "%u.%u.%u.%u", m_data.a1, m_data.a2, m_data.a3, m_data.a4);
	return result;
}

void IBannedClient::Load(CInifile&, const shared_str& section)
{
	HAddr.set(section.c_str());
}

void IBannedClient::Save(CInifile&)
{
}

xr_string IBannedClient::BannedTimeTo() const
{
	return {};
}

IClient::IClient(CTimer* timer) : stats(timer)
{
	flags.bLocal = FALSE;
	flags.bConnected = FALSE;
	flags.bReconnect = FALSE;
	flags.bVerified = TRUE;
	dwTime_LastUpdate = 0;
	m_dwPort = 0;
	process_id = 0;
	server = nullptr;
}

IClient::~IClient() = default;

void IClient::_SendTo_LL(const void* data, u32 size, u32 flags, u32 timeout)
{
	if (server)
		server->SendTo_LL(ID, const_cast<void*>(data), size, flags, timeout);
}

void IClientStatistic::Update(DPN_CONNECTION_INFO& info)
{
	ci_last = info;
}

IPureServer::IPureServer(CTimer* timer, BOOL dedicated)
{
	NET = nullptr;
	net_Address_device = nullptr;
	SV_Client = nullptr;
	psNET_Port = 0;
	device_timer = timer;
	m_bDedicated = dedicated;
	stats.clear();
	stats.dwSendTime = TimeGlobal(device_timer);
#ifdef DEBUG
	sender_functor_invoked = false;
#endif
}

IPureServer::~IPureServer()
{
	for (IBannedClient* client : BannedAddresses)
		xr_delete(client);
	BannedAddresses.clear();
	psNET_direct_connect = FALSE;
}

IClient* IPureServer::ID_to_client(ClientID id, bool)
{
	return GetClientByID(id);
}

IPureServer::EConnect IPureServer::Connect(LPCSTR options, GameDescriptionData&)
{
	connect_options = options ? options : "";
	psNET_direct_connect = options && strstr(options, "/single");
	if (psNET_direct_connect)
		return ErrNoError;

	Msg("! Native Linux server networking is unavailable");
	return ErrConnect;
}

void IPureServer::Disconnect()
{
}

HRESULT IPureServer::net_Handler(u32, PVOID)
{
	return S_OK;
}

void IPureServer::SendTo_LL(ClientID, void*, u32, u32, u32)
{
}

void IPureServer::SendTo_Buf(ClientID id, void* data, u32 size, u32 flags, u32 timeout)
{
	SendTo_LL(id, data, size, flags, timeout);
}

void IPureServer::Flush_Clients_Buffers()
{
}

void IPureServer::SendTo(ClientID id, NET_Packet& packet, u32 flags, u32 timeout)
{
	SendTo_LL(id, packet.B.data, packet.B.count, flags, timeout);
}

void IPureServer::SendBroadcast_LL(ClientID, void*, u32, u32)
{
}

void IPureServer::SendBroadcast(ClientID exclude, NET_Packet& packet, u32 flags)
{
	SendBroadcast_LL(exclude, packet.B.data, packet.B.count, flags);
}

u32 IPureServer::OnMessage(NET_Packet&, ClientID)
{
	return 0;
}

void IPureServer::OnCL_Connected(IClient*)
{
}

void IPureServer::OnCL_Disconnected(IClient*)
{
}

BOOL IPureServer::HasBandwidth(IClient*)
{
	return TRUE;
}

void IPureServer::UpdateClientStatistic(IClient*)
{
}

void IPureServer::ClearStatistic()
{
	stats.clear();
}

bool IPureServer::DisconnectClient(IClient*, LPCSTR)
{
	return false;
}

bool IPureServer::DisconnectAddress(const ip_address&, LPCSTR)
{
	return false;
}

bool IPureServer::GetClientAddress(IDirectPlay8Address*, ip_address& address, DWORD* port)
{
	address.m_data.data = 0;
	if (port)
		*port = 0;
	return false;
}

bool IPureServer::GetClientAddress(ClientID, ip_address& address, DWORD* port)
{
	address.m_data.data = 0;
	if (port)
		*port = 0;
	return false;
}

IBannedClient* IPureServer::GetBannedClient(const ip_address&)
{
	return nullptr;
}

void IPureServer::BanClient(IClient*, u32)
{
}

void IPureServer::BanAddress(const ip_address&, u32)
{
}

void IPureServer::UnBanAddress(const ip_address&)
{
}

void IPureServer::Print_Banned_Addreses()
{
}

void IPureServer::BannedList_Save()
{
}

void IPureServer::BannedList_Load()
{
}

void IPureServer::IpList_Load()
{
}

void IPureServer::IpList_Unload()
{
}

bool IPureServer::IsPlayerIPDenied(u32)
{
	return false;
}

void IPureServer::UpdateBannedList()
{
}

LPCSTR IPureServer::GetBannedListName()
{
	return "banned.ltx";
}

void IPureServer::client_link_aborted(ClientID)
{
}

void IPureServer::client_link_aborted(IClient*)
{
}

void IPureServer::_Recieve(const void*, u32, u32)
{
}
