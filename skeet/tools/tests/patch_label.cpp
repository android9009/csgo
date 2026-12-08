#include "skeet/skins/patch_label.hpp"
#include <cassert>
int main() {
    using skeet::skins::patch_label;
    assert(patch_label("patch_banana") == "banana");
    assert(patch_label("patch_boss") == "boss");
    assert(patch_label("hello") == "hello");
    assert(patch_label("patch_").empty());
    assert(patch_label("").empty());
}
