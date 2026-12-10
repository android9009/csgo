#include "CCheckBoxWidget.hpp"

#include "../Core/CStyleManager.hpp"

#include <ImGui/im_anim.h>

namespace GitMenu
{
	CCheckBoxWidget::CCheckBoxWidget( const char* name , const char* description , bool* value , bool separatorAfter )
		: IWidget( name ? name : "" , description ? description : "" )
		, m_Value( value )
		, m_SeparatorAfter( separatorAfter )
	{
	}

	auto CCheckBoxWidget::OnRenderImGui() -> void
	{
		const auto scale = GetStyleManager()->GetDpiScale();
		const auto& palette = GetStyleManager()->GetNavigationColors();
		auto* font = GetAndromedaGUI()->GetDefaultFont();

		ImGui::PushID( this );

		const auto rowHeight = 34.f * scale;
		const auto availWidth = ImMax( 1.f , ImGui::GetContentRegionAvail().x );
		const auto rowMin = ImGui::GetCursorScreenPos();

		auto* drawList = ImGui::GetWindowDrawList();

		// Label on the left.
		if ( !m_Name.empty() )
		{
			ImGui::PushFont( font , 15.f * scale );
			const auto textSize = ImGui::CalcTextSize( m_Name.c_str() );
			ImGui::PopFont();

			drawList->AddText( font , 15.f * scale ,
				ImVec2( rowMin.x , rowMin.y + ( rowHeight - textSize.y ) * 0.5f ) ,
				ImGui::GetColorU32( palette.Text ) , m_Name.c_str() );
		}

		ImGui::BeginDisabled( !m_Value );

		const auto animationId = ImGui::GetID( "##ToggleAnimation" );
		const auto ease = iam_ease_preset( iam_ease_out_cubic );
		const auto deltaTime = ImGui::GetIO().DeltaTime;

		if ( !m_AnimationInitialized )
		{
			iam_tween_float( animationId , 0 , m_Value && *m_Value ? 1.f : 0.f , 0.f , ease , iam_policy_cut , deltaTime );
			m_AnimationInitialized = true;
		}

		// Animated pill toggle on the right.
		const auto size = ImVec2( 40.f * scale , 20.f * scale );
		const auto position = ImVec2( rowMin.x + availWidth - size.x , rowMin.y + ( rowHeight - size.y ) * 0.5f );

		ImGui::SetCursorScreenPos( position );
		ImGui::PushStyleVar( ImGuiStyleVar_FrameRounding , 10.f * scale );

		if ( ImGui::Button( "##Toggle" , size ) && m_Value )
			*m_Value = !*m_Value;

		ImGui::PopStyleVar();

		const auto enabled = m_Value && *m_Value;
		const auto progress = ImClamp( iam_tween_float( animationId , 0 , enabled ? 1.f : 0.f , m_ToggleDuration , ease , iam_policy_crossfade , deltaTime ) , 0.f , 1.f );
		const auto backgroundOff = ImGui::GetStyleColorVec4( ImGui::IsItemHovered() ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg );
		const auto background = ImLerp( backgroundOff , ImGui::GetStyleColorVec4( ImGuiCol_CheckMark ) , progress );

		drawList->AddRectFilled( position , position + size , ImGui::GetColorU32( background ) , 10.f * scale );
		drawList->AddRect( position , position + size , ImGui::GetColorU32( ImLerp( palette.Border , background , progress ) ) , 10.f * scale );

		const auto thumbMin = position + ImVec2( ImLerp( 3.f , 23.f , progress ) * scale , 3.f * scale );
		const auto thumbMax = thumbMin + ImVec2( 14.f * scale , 14.f * scale );

		drawList->AddRectFilled( thumbMin , thumbMax , ImGui::GetColorU32( ImVec4( 1.f , 1.f , 1.f , 1.f ) ) , 7.f * scale );

		auto thumbBorder = palette.Border;
		thumbBorder.w *= 1.f - progress;
		drawList->AddRect( thumbMin , thumbMax , ImGui::GetColorU32( thumbBorder ) , 7.f * scale );

		ImGui::EndDisabled();

		// Description rides on the row hover.
		if ( !m_Description.empty() && ImGui::IsMouseHoveringRect( rowMin , ImVec2( rowMin.x + availWidth , rowMin.y + rowHeight ) ) )
			ImGui::SetTooltip( "%s" , m_Description.c_str() );

		if ( m_SeparatorAfter )
		{
			ImGui::SetCursorScreenPos( ImVec2( rowMin.x , rowMin.y + rowHeight + 10.f * scale ) );
			ImGui::Separator();
			ImGui::SetCursorScreenPos( ImGui::GetCursorScreenPos() + ImVec2( 0.f , 10.f * scale ) );
		}
		else
		{
			ImGui::SetCursorScreenPos( ImVec2( rowMin.x , rowMin.y + rowHeight + 4.f * scale ) );
		}

		// Trailing item so the window boundary grows past the cursor move above.
		// Zero spacing keeps the row seam exactly where it was placed.
		ImGui::PushStyleVar( ImGuiStyleVar_ItemSpacing , ImVec2( 0.f , 0.f ) );
		ImGui::Dummy( ImVec2( 0.f , 0.f ) );
		ImGui::PopStyleVar();

		ImGui::PopID();
	}
}
