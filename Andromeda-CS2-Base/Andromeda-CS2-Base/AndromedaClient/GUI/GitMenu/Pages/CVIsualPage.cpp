#include "CVIsualPage.hpp"

#include "../Custom/CCheckBoxWidget.hpp"
#include "../Custom/CSectionBar.hpp"
#include "../Custom/CComboBoxWidget.hpp"

#include <AndromedaClient/Settings/Settings.hpp>

namespace GitMenu
{
	CVIsualGlobalSubPage::CVIsualGlobalSubPage()
	{
		auto pSectionGeneral = std::make_unique<CSectionBar>( "General" );

		pSectionGeneral->AddWidget( std::make_unique<CCheckBoxWidget>( "Active" , "Enable visual features." , &Settings::Visual::Active , true ) );
		pSectionGeneral->AddWidget( std::make_unique<CCheckBoxWidget>( "Team" , "Enable visual features for team members." , &Settings::Visual::Team , true ) );
		pSectionGeneral->AddWidget( std::make_unique<CCheckBoxWidget>( "Enemy" , "Enable visual features for enemy players." , &Settings::Visual::Enemy , true ) );
		pSectionGeneral->AddWidget( std::make_unique<CCheckBoxWidget>( "Only Visible" , "Show only visible players." , &Settings::Visual::OnlyVisible , true ) );

		auto pSectionBoxes = std::make_unique<CSectionBar>( "Player Box" );

		pSectionBoxes->AddWidget( std::make_unique<CCheckBoxWidget>( "Player Box" , "Show player boxes for players." , &Settings::Visual::PlayerBox , true ) );
		pSectionBoxes->AddWidget( std::make_unique<GitMenu::CComboBoxWidget>( "Player Box Type" , "Select the type of player box to display." , &Settings::Visual::PlayerBoxType ,
			std::vector<std::string>{ "Default (Box)" , "Outlined Box" , "Coal Box" , "Outlined Coal Box" }
		) );

		auto pSectionBones = std::make_unique<CSectionBar>( "Bones" );

		pSectionBones->AddWidget( std::make_unique<CCheckBoxWidget>( "Bone ESP" , "Show bone outlines for players." , &Settings::Visual::BoneESP , true ) );
		pSectionBones->AddWidget( std::make_unique<CCheckBoxWidget>( "Bone ESP Team" , "Show bone outlines for team members." , &Settings::Visual::BoneESPTeam , true ) );
		pSectionBones->AddWidget( std::make_unique<CCheckBoxWidget>( "Bone ESP Enemy" , "Show bone outlines for enemy players." , &Settings::Visual::BoneESPEnemy , true ) );

		auto pSectionGlow = std::make_unique<CSectionBar>( "Glow" );

		pSectionGlow->AddWidget( std::make_unique<CCheckBoxWidget>( "Glow" , "Show glow effects for players." , &Settings::Visual::Glow , true ) );
		pSectionGlow->AddWidget( std::make_unique<CCheckBoxWidget>( "Glow Team" , "Show glow effects for team members." , &Settings::Visual::GlowTeam , true ) );
		pSectionGlow->AddWidget( std::make_unique<CCheckBoxWidget>( "Glow Enemy" , "Show glow effects for enemy players." , &Settings::Visual::GlowEnemy , true ) );

		for ( const auto& pSection : { pSectionGeneral.get() , pSectionBoxes.get() , pSectionBones.get() , pSectionGlow.get() } )
		{
			for ( const auto& widget : pSection->GetChildren() )
				widget->AddTag( "visual" );
		}

		AddWidget( std::move( pSectionGeneral ) );
		AddWidget( std::move( pSectionBoxes ) );
		AddWidget( std::move( pSectionBones ) );
		AddWidget( std::move( pSectionGlow ) );
	}

	auto CVIsualGlobalSubPage::OnRender() -> void
	{
		// Two-column card layout: General + Bones on the left, Player Box + Glow on the right.
		const auto& widgets = GetWidgets();

		if ( widgets.empty() )
			return;

		const auto spacing = ImGui::GetStyle().ItemSpacing.x;
		const auto columnWidth = ImMax( 1.f , ( ImGui::GetContentRegionAvail().x - spacing ) * 0.5f );

		ImGui::BeginChild( "##VisualLeft" , ImVec2( columnWidth , 0.f ) , ImGuiChildFlags_None , ImGuiWindowFlags_NoBackground );

		if ( widgets.size() > 0 && widgets[ 0 ] )
			widgets[ 0 ]->OnRenderImGui();

		if ( widgets.size() > 2 && widgets[ 2 ] )
			widgets[ 2 ]->OnRenderImGui();

		ImGui::EndChild();

		ImGui::SameLine();

		ImGui::BeginChild( "##VisualRight" , ImVec2( columnWidth , 0.f ) , ImGuiChildFlags_None , ImGuiWindowFlags_NoBackground );

		if ( widgets.size() > 1 && widgets[ 1 ] )
			widgets[ 1 ]->OnRenderImGui();

		if ( widgets.size() > 3 && widgets[ 3 ] )
			widgets[ 3 ]->OnRenderImGui();

		ImGui::EndChild();
	}
}
