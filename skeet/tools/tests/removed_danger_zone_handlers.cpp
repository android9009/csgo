#include "skeet/esp/entity_overlay.hpp"
#include <cassert>
int main(){using namespace skeet::esp; for(auto x : {0x24E7D8E9u,0x5AA1386Du,0xAE060272u,0xD3227436u,0xDBDC655Cu}) assert(entity_overlay_handler(x)==EntityOverlayHandler::none); assert(entity_overlay_handler(0x1A122BDFu)==EntityOverlayHandler::hostage); assert(entity_overlay_handler(0xCD91F684u)==EntityOverlayHandler::defuse_kit); assert(entity_overlay_handler(0xE1614C81u)==EntityOverlayHandler::planted_bomb);}
