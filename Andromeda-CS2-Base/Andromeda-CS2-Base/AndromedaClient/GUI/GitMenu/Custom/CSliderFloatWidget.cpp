#include "CSliderFloatWidget.hpp"

#include "../Core/CStyleManager.hpp"

namespace GitMenu
{
	CSliderFloatWidget::CSliderFloatWidget( const char* name , const char* description , float* value , float minValue , float maxValue , const char* format , bool separatorAfter )
		: IWidget( name ? name : "" , description ? description : "" )
		, m_Value( value )
		, m_MinValue( minValue )
		, m_MaxValue( maxValue )
		, m_Format( format ? format : "%.2f" )
		, m_SeparatorAfter( separatorAfter )
	{
	}

	auto CSliderFloatWidget::OnRenderImGui() -> void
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

		// Slider on the right.
		const auto sliderWidth = ImMin( 220.f * scale , availWidth * 0.5f );
		const auto position = ImVec2( rowMin.x + availWidth - sliderWidth , rowMin.y + ( rowHeight - 22.f * scale ) * 0.5f );

		ImGui::SetCursorScreenPos( position );
		ImGui::PushFont( font , 14.f * scale );
		ImGui::BeginDisabled( !m_Value || m_MinValue >= m_MaxValue );
		ImGui::SetNextItemWidth( sliderWidth );

		auto fallback = m_MinValue;
		ImGui::SliderFloat( "##Value" , m_Value ? m_Value : &fallback , m_MinValue , m_MaxValue , m_Format.c_str() , ImGuiSliderFlags_AlwaysClamp );

		ImGui::EndDisabled();
		ImGui::PopFont();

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
