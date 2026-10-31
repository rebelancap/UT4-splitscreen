// UTSplit M3 (LAN) — net modes, listen-server local players, LAN-client split-join, client leave (DESIGN.md §2.4).
//
// Net mode: UWorld::GetNetMode (export ?GetNetMode@UWorld@@QEBA?AW4ENetMode@@XZ, reads World+0x38 NetDriver):
// 0 NM_Standalone, 1 NM_DedicatedServer, 2 NM_ListenServer, 3 NM_Client. Net_Mode() returns it for the
// current game world (the viewport's world), -1 before the first tick.
#pragma once

struct funchook;

enum { UTS_NM_STANDALONE = 0, UTS_NM_DEDICATED = 1, UTS_NM_LISTEN = 2, UTS_NM_CLIENT = 3 };

void  Net_Init(const wchar_t* CmdLine);
int   Net_PrepareHooks(funchook* Hooks);    // 0 = all prepared
void  Net_Tick(void* GameInstance, void* World);
bool  Net_Exec(const wchar_t* Rest);        // utsplit.net: dump net mode, local players, connections

int   Net_Mode();                           // see above
bool  Net_IsClient();
bool  Net_IsListen();

// Listen server: a local player whose PC is spawned with "?VersionCheck=1" (AUTGameSession::ApproveLogin rejects a
// non-standalone login without it). Returns the LP or null (OutErr filled, wide).
void* Net_ListenAddPlayer(void* GameInstance, void* World, int ControllerId, wchar_t* OutErr, int ErrCount);

// LAN client: may another split-join be sent on this connection? (the server's child list never shrinks on a host
// without UTSplit; > 6 split players per connection kicks the whole client). Why = a note for P1 when false.
bool  Net_ClientJoinAllowed(const wchar_t** Why);
void  Net_ClientJoinSent();
// LAN client: leave = ask the server to drop the child connection (utsplit.leave via ServerMutate; a host with UTSplit
// removes it), drop our client-side child, then RemoveLocalPlayer. Returns RemoveLocalPlayer's result.
bool  Net_ClientLeave(void* GameInstance, void* LocalPlayer);
// LAN client: push a player's name to the server (ServerChangeName on its replicated PC). No-op otherwise.
void  Net_PushName(int Slot, void* LocalPlayer, const wchar_t* Name);

// Server RPCs that work in every net mode: the RPC thunk on a client, the _Implementation otherwise (authority).
void  Net_ServerSuicide(void* PC);
void  Net_ServerSwitchTeam(void* PC);
void  Net_ServerToggleWarmup(void* PC);
void  Net_ServerRestartPlayer(void* PC);

// Listen server: UWorld::ServerTravel(Url, bAbsolute=true) so connected clients follow (open would drop them).
bool  Net_ServerTravel(const wchar_t* Url);
