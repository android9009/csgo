#include "CMenuController.hpp"
#include "CPageManager.hpp"

#include <Common/Include/Config.hpp>

#include "Pages/CPageRegistry.hpp"
#include "Core/CResourceManager.hpp"
#include "Core/CStyleManager.hpp"
#include "Resources/ResourceCatalog.hpp"

#include <ImGui/imgui_internal.h>

static auto g_MenuController = CMenuController{};

auto CMenuController::Init() -> void
{
	CPageRegistry::RegisterAll( GetPageManager() );
}

auto CMenuController::RenderTabBar( CPageManager* pPageManager , float scale ) -> void
{
	auto* pDrawList = ImGui::GetWindowDrawList();
	auto* pIconFont = GetAndromedaGUI()->GetFontAwesome7ProIcons();
	auto* pFont = GetAndromedaGUI()->GetDefaultFont();

	const auto& palette = GetStyleManager()->GetNavigationColors();
	const auto accent = GetStyleManager()->accentColor;

	const auto barHeight = 48.f * scale;
	const auto tabHeight = 32.f * scale;
	const auto iconBox = 16.f * scale;

	const auto origin = ImGui::GetCursorScreenPos();
	const auto windowPos = ImGui::GetWindowPos();

	auto cursorX = origin.x + 12.f * scale;

	// Logo + wordmark.
	{
		const auto logoSize = 22.f * scale;
		const auto logoMin = ImVec2( cursorX , origin.y + ( barHeight - logoSize ) * 0.5f );

		const auto texture = GetResourceManager()->GetTexture( EResource::AndromedaIcon );

		if ( texture._TexData || texture._TexID != ImTextureID_Invalid )
		{
			pDrawList->AddImageRounded( texture , logoMin , logoMin + ImVec2( logoSize , logoSize ) ,
				ImVec2( 0.f , 0.f ) , ImVec2( 1.f , 1.f ) , ImGui::GetColorU32( ImVec4( 1.f , 1.f , 1.f , 1.f ) ) , 6.f * scale );
		}

		cursorX += logoSize + 10.f * scale;

		ImGui::PushFont( pFont , 17.f * scale );
		const auto wordSize = ImGui::CalcTextSize( "andromeda" );
		ImGui::PopFont();

		pDrawList->AddText( pFont , 17.f * scale ,
			ImVec2( cursorX , origin.y + ( barHeight - wordSize.y ) * 0.5f ) ,
			ImGui::GetColorU32( palette.Text ) , "andromeda" );

		cursorX += wordSize.x + 22.f * scale;
	}

	// Tabs.
	for ( int i = 0; i < pPageManager->GetPageCount(); i++ )
	{
		if ( !pPageManager->IsPageVisible( i ) )
			continue;

		const auto* szName = pPageManager->GetPageDisplayName( i );
		const auto* szFaIcon = pPageManager->GetPageFontAwesomeIcon( i );
		const auto bActive = ( pPageManager->GetActivePageId() == pPageManager->GetPageId( i ) );

		ImGui::PushFont( pFont , 15.f * scale );
		const auto textSize = ImGui::CalcTextSize( szName ? szName : "" );
		ImGui::PopFont();

		const auto hasIcon = pIconFont && szFaIcon && szFaIcon[0] != u8'\0';
		const auto tabWidth = 28.f * scale + ( hasIcon ? iconBox + 8.f * scale : 0.f ) + textSize.x;

		const auto tabMin = ImVec2( cursorX , origin.y + ( barHeight - tabHeight ) * 0.5f );
		const auto tabMax = ImVec2( tabMin.x + tabWidth , tabMin.y + tabHeight );

		ImGui::SetCursorScreenPos( tabMin );
		ImGui::PushID( i );

		ImGui::PushStyleVar( ImGuiStyleVar_FrameRounding , 8.f * scale );
		ImGui::PushStyleColor( ImGuiCol_Button , ImVec4( 0.f , 0.f , 0.f , 0.f ) );
		ImGui::PushStyleColor( ImGuiCol_ButtonHovered , ImVec4( 1.f , 1.f , 1.f , 0.06f ) );
		ImGui::PushStyleColor( ImGuiCol_ButtonActive , ImVec4( 1.f , 1.f , 1.f , 0.09f ) );

		const auto bPressed = ImGui::Button( "##Tab" , ImVec2( tabWidth , tabHeight ) );

		ImGui::PopStyleColor( 3 );
		ImGui::PopStyleVar();

		const auto bHovered = ImGui::IsItemHovered();

		if ( bActive )
		{
			auto pillFill = accent;
			pillFill.w = 0.16f;

			auto pillBorder = accent;
			pillBorder.w = 0.35f;

			pDrawList->AddRectFilled( tabMin , tabMax , ImGui::GetColorU32( pillFill ) , 8.f * scale );
			pDrawList->AddRect( tabMin , tabMax , ImGui::GetColorU32( pillBorder ) , 8.f * scale );
		}
		else if ( bHovered )
		{
			pDrawList->AddRectFilled( tabMin , tabMax , ImGui::GetColorU32( ImVec4( 1.f , 1.f , 1.f , 0.05f ) ) , 8.f * scale );
		}

		auto contentX = tabMin.x + 14.f * scale;
		const auto iconColor = bActive ? accent : palette.Muted;
		const auto textColor = bActive ? palette.Text : palette.Muted;

		if ( hasIcon )
		{
			const auto* szText = reinterpret_cast<const char*>( szFaIcon );
			auto fontSize = CAndromedaGUI::m_IconsFontSize * scale;
			auto iconSize = pIconFont->CalcTextSizeA( fontSize , FLT_MAX , 0.f , szText );

			if ( iconSize.x > 0.f && iconSize.y > 0.f )
			{
				fontSize *= ImMin( 1.f , ImMin( iconBox / iconSize.x , iconBox / iconSize.y ) );
				iconSize = pIconFont->CalcTextSizeA( fontSize , FLT_MAX , 0.f , szText );

				pDrawList->AddText( pIconFont , fontSize ,
					ImVec2( contentX + ( iconBox - iconSize.x ) * 0.5f , tabMin.y + ( tabHeight - iconSize.y ) * 0.5f ) ,
					ImGui::GetColorU32( iconColor ) , szText );
			}

			contentX += iconBox + 8.f * scale;
		}

		pDrawList->AddText( pFont , 15.f * scale ,
			ImVec2( contentX , tabMin.y + ( tabHeight - textSize.y ) * 0.5f ) ,
			ImGui::GetColorU32( textColor ) , szName ? szName : "" );

		ImGui::PopID();

		if ( bPressed )
			pPageManager->SetActivePage( pPageManager->GetPageId( i ) );

		cursorX = tabMax.x + 6.f * scale;
	}

	// Full-bleed separator under the bar.
	pDrawList->AddLine(
		ImVec2( windowPos.x , origin.y + barHeight ) ,
		ImVec2( windowPos.x + ImGui::GetWindowSize().x , origin.y + barHeight ) ,
		ImGui::GetColorU32( palette.Border ) );

	ImGui::SetCursorScreenPos( ImVec2( origin.x , origin.y + barHeight ) );
}

auto CMenuController::RenderSubPageChips( CPageManager* pPageManager , float scale ) -> void
{
	const auto subPageCount = pPageManager->GetActiveSubPageCount();

	if ( subPageCount <= 1 )
		return;

	auto* pDrawList = ImGui::GetWindowDrawList();
	auto* pIconFont = GetAndromedaGUI()->GetFontAwesome7ProIcons();
	auto* pFont = GetAndromedaGUI()->GetDefaultFont();

	const auto& palette = GetStyleManager()->GetNavigationColors();
	const auto accent = GetStyleManager()->accentColor;

	const auto rowHeight = 44.f * scale;
	const auto chipHeight = 28.f * scale;
	const auto iconBox = 13.f * scale;

	const auto origin = ImGui::GetCursorScreenPos();

	auto cursorX = origin.x + 12.f * scale;

	for ( int i = 0; i < subPageCount; i++ )
	{
		const auto* szId = pPageManager->GetActiveSubPageId( i );
		const auto* szName = pPageManager->GetActiveSubPageDisplayName( i );
		const auto* szFaIcon = pPageManager->GetActiveSubPageFontAwesomeIcon( i );

		if ( !szId )
			continue;

		const auto bActive = ( pPageManager->GetActiveSubPageId() == szId );

		ImGui::PushFont( pFont , 14.f * scale );
		const auto textSize = ImGui::CalcTextSize( szName ? szName : "" );
		ImGui::PopFont();

		const auto hasIcon = pIconFont && szFaIcon && szFaIcon[0] != u8'\0';
		const auto chipWidth = 22.f * scale + ( hasIcon ? iconBox + 6.f * scale : 0.f ) + textSize.x;

		const auto chipMin = ImVec2( cursorX , origin.y + ( rowHeight - chipHeight ) * 0.5f );
		const auto chipMax = ImVec2( chipMin.x + chipWidth , chipMin.y + chipHeight );

		ImGui::SetCursorScreenPos( chipMin );
		ImGui::PushID( szId );

		ImGui::PushStyleVar( ImGuiStyleVar_FrameRounding , 14.f * scale );
		ImGui::PushStyleColor( ImGuiCol_Button , ImVec4( 0.f , 0.f , 0.f , 0.f ) );
		ImGui::PushStyleColor( ImGuiCol_ButtonHovered , ImVec4( 1.f , 1.f , 1.f , 0.06f ) );
		ImGui::PushStyleColor( ImGuiCol_ButtonActive , ImVec4( 1.f , 1.f , 1.f , 0.09f ) );

		const auto bPressed = ImGui::Button( "##Chip" , ImVec2( chipWidth , chipHeight ) );

		ImGui::PopStyleColor( 3 );
		ImGui::PopStyleVar();

		if ( bActive )
		{
			auto pillFill = accent;
			pillFill.w = 0.16f;

			pDrawList->AddRectFilled( chipMin , chipMax , ImGui::GetColorU32( pillFill ) , 14.f * scale );
		}

		auto contentX = chipMin.x + 11.f * scale;

		if ( hasIcon )
		{
			const auto* szText = reinterpret_cast<const char*>( szFaIcon );
			auto fontSize = CAndromedaGUI::m_IconsFontSize * scale;
			auto iconSize = pIconFont->CalcTextSizeA( fontSize , FLT_MAX , 0.f , szText );

			if ( iconSize.x > 0.f && iconSize.y > 0.f )
			{
				fontSize *= ImMin( 1.f , ImMin( iconBox / iconSize.x , iconBox / iconSize.y ) );
				iconSize = pIconFont->CalcTextSizeA( fontSize , FLT_MAX , 0.f , szText );

				pDrawList->AddText( pIconFont , fontSize ,
					ImVec2( contentX + ( iconBox - iconSize.x ) * 0.5f , chipMin.y + ( chipHeight - iconSize.y ) * 0.5f ) ,
					ImGui::GetColorU32( bActive ? accent : palette.Muted ) , szText );
			}

			contentX += iconBox + 6.f * scale;
		}

		pDrawList->AddText( pFont , 14.f * scale ,
			ImVec2( contentX , chipMin.y + ( chipHeight - textSize.y ) * 0.5f ) ,
			ImGui::GetColorU32( bActive ? palette.Text : palette.Muted ) , szName ? szName : "" );

		ImGui::PopID();

		if ( bPressed )
			pPageManager->SetActiveSubPage( szId );

		cursorX = chipMax.x + 8.f * scale;
	}

	ImGui::SetCursorScreenPos( ImVec2( origin.x , origin.y + rowHeight ) );
}

auto CMenuController::OnRender( bool* bOpen ) -> void
{
	ImGui::SetNextWindowSize( ImVec2( 1000.f , 640.f ) , ImGuiCond_Once );

	if ( !ImGui::Begin( CHEAT_NAME , bOpen ) )
	{
		ImGui::End();
		return;
	}

	const auto scale = GetStyleManager()->GetDpiScale();

	auto* pPageMgr = GetPageManager();

	RenderTabBar( pPageMgr , scale );
	RenderSubPageChips( pPageMgr , scale );

	// Each page/subpage owns a separate ImGui child, including its scroll state.
	ImGui::PushID( pPageMgr->GetActivePageId().c_str() );
	ImGui::PushID( pPageMgr->GetActiveSubPageId().c_str() );
	ImGui::BeginChild( "##PageContent" , ImGui::GetContentRegionAvail() , ImGuiChildFlags_AlwaysUseWindowPadding );

	pPageMgr->RenderActivePage();

	ImGui::EndChild();
	ImGui::PopID();
	ImGui::PopID();

	ImGui::End();
}

auto GetMenuController() -> CMenuController*
{
	return &g_MenuController;
}
