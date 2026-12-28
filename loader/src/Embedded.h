#pragma once
#include <cstddef>

namespace nl::embed {

struct Blob {
    const unsigned char* data;
    size_t size;
};

Blob Avatar();
Blob Neverlose();
Blob Skeet();
Blob Valorant();
Blob Apex();
Blob CheatsJson();

// Filled in by tools/embed_manifest.py (spelled out here so regenerating this
// file does not drop the declarations the loader needs).
Blob Manifest();
Blob SkeetManifest();

} // namespace nl::embed
