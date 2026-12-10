#pragma once

#include <AndromedaClient/CAndromedaGUI.hpp>

class CPageManager;

class CMenuController final
{
public:
	auto Init() -> void;
	auto OnRender( bool* bOpen = nullptr ) -> void;

private:
	// Top tab strip: logo + one icon tab per page.
	auto RenderTabBar( CPageManager* pPageManager , float scale ) -> void;
	// Secondary pill row for pages with more than one subpage.
	auto RenderSubPageChips( CPageManager* pPageManager , float scale ) -> void;
};

auto GetMenuController() -> CMenuController*;
