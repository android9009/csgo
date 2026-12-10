#include "Hook_CreateMove.hpp"

#include <CS2/SDK/SDK.hpp>
#include <CS2/SDK/Interface/IEngineToClient.hpp>
#include <CS2/SDK/Update/CCSGOInput.hpp>

#include <AndromedaClient/CAndromedaClient.hpp>

#include <GameClient/CL_Players.hpp>
#include <GameClient/CL_Bypass.hpp>

auto Hook_CreateMove( CCSGOInput* pCCSGOInput , uint32_t split_screen_index , char a3 ) -> bool
{
	// pass through until the cheat finished initializing: early injection must not
	// touch half-resolved SDK state (EngineToClient and friends are not captured yet)
	if ( !IsCheatReady() )
		return CreateMove_o( pCCSGOInput , split_screen_index , a3 );

	auto Result = false;

	if ( auto* pLocalPlayerController = GetCL_Players()->GetLocalPlayerController(); pLocalPlayerController )
	{
		Result = CreateMove_o( pCCSGOInput , split_screen_index , a3 );
		const auto pUserCmd = pCCSGOInput->GetUserCmd( pLocalPlayerController );

		if ( !pUserCmd )
			return Result;

		if ( SDK::Interfaces::EngineToClient() && SDK::Interfaces::EngineToClient()->IsInGame() && GetCL_Players()->GetLocalPlayerPawn() )
		{
			GetCL_Bypass()->PreClientCreateMove( pUserCmd );
			GetAndromedaClient()->OnCreateMove( pCCSGOInput , pUserCmd );
			GetCL_Bypass()->PostClientCreateMove( pCCSGOInput , pUserCmd );
		}
	}

	return Result;
}

auto Hook_MessageLite_SerializePartialToArray( google::protobuf::Message* pMsg , void* out_buffer , int size ) -> bool
{
#if DISABLE_PROTOBUF == 0
	const google::protobuf::Descriptor* descriptor = pMsg->GetDescriptor();
	const std::string message_name = descriptor->name();

	if ( IsCheatReady() && message_name == XorStr( "CBaseUserCmdPB" ) )
	{
		GetCL_Bypass()->OnCBaseUserCmdPB( reinterpret_cast<CBaseUserCmdPB*>( pMsg ) );
	}
#endif

	return MessageLite_SerializePartialToArray_o( pMsg , out_buffer , size );
}
