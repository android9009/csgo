#include "skeet/esp/viewmodel_views.hpp"
#include <cassert>
int main() {
    using skeet::esp::viewmodel_view_enabled;
    for (int mask=0; mask<4; ++mask) {
        assert(viewmodel_view_enabled(mask,false) == bool(mask & 1));
        assert(viewmodel_view_enabled(mask,true) == bool(mask & 2));
    }
}
