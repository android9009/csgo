#include "doctest.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

#include "Catalog.h"
#include "Embedded.h"
#include "Sha256.h"

namespace {

std::filesystem::path TempDir(const char* tag) {
    static unsigned counter = 0;
    const auto base = std::filesystem::temp_directory_path();
    const auto dir = base / (std::string("nl_catalog_test_") + tag + "_" +
                             std::to_string(static_cast<unsigned long long>(counter++)));
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
    return dir;
}

constexpr const char* kManifest = R"({
  "schema": 1,
  "repo": "android9009/csgo",
  "default_ref": "arena/test-branch",
  "manifest_url": "https://example.invalid/versions.json",
  "injector": { "path": "injector.exe", "sha256": "0000000000000000000000000000000000000000000000000000000000000000" },
  "versions": [
    {
      "id": "release-1.3.0",
      "name": "Release",
      "version": "1.3.0",
      "ref": "nightly",
      "path": "neverlose.dll",
      "sha256": "4320de9acd956a97a3a4e54d1bb05f3adbfa01fc8bc12ffe06b753914053941b",
      "build_date": "2026-12-24",
      "notes": "- embedded server\n- fixed offsets"
    },
    {
      "id": "unpublished-local",
      "name": "Local build"
    }
  ]
})";

} // namespace

TEST_CASE("sha256 matches FIPS vectors") {
    using nl::crypto::MatchesHex;
    using nl::crypto::Sha256Of;

    CHECK(MatchesHex(Sha256Of(""),
                     "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    CHECK(MatchesHex(Sha256Of("abc"),
                     "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    CHECK(MatchesHex(
        Sha256Of("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
    CHECK_FALSE(MatchesHex(Sha256Of("abc"),
                           "0000000000000000000000000000000000000000000000000000000000000000"));
    CHECK_FALSE(MatchesHex(Sha256Of("abc"), "too-short"));
}

TEST_CASE("manifest parsing yields fetchable and local-only entries") {
    nl::catalog::Catalog catalog;
    std::string error;
    REQUIRE(nl::catalog::ParseManifest(kManifest, catalog, &error));
    CHECK(error.empty());
    CHECK(catalog.repo == "android9009/csgo");
    CHECK(catalog.versions.size() == 2);

    const auto& release = catalog.versions[0];
    CHECK(release.id == "release-1.3.0");
    CHECK(release.published);
    CHECK(release.sha256.size() == 64);
    CHECK(release.buildDate > 0);
    CHECK_FALSE(release.Installed());
    CHECK(nl::catalog::RawUrl(catalog, release) ==
          "https://github.com/android9009/csgo/raw/nightly/neverlose.dll");

    // An entry with no ref/path inherits default_ref but must stay unpublished.
    const auto& localOnly = catalog.versions[1];
    CHECK(localOnly.id == "unpublished-local");
    CHECK_FALSE(localOnly.published);
    CHECK(nl::catalog::RawUrl(catalog, localOnly).empty());
}

TEST_CASE("manifest rejects non-JSON and empty version lists") {
    nl::catalog::Catalog catalog;
    std::string error;
    CHECK_FALSE(nl::catalog::ParseManifest("not json", catalog, &error));
    CHECK_FALSE(error.empty());

    CHECK_FALSE(nl::catalog::ParseManifest(R"({"versions":[]})", catalog, &error));
    CHECK_FALSE(nl::catalog::ParseManifest(R"({"schema":1})", catalog, &error));
}

TEST_CASE("ids are sanitized and bad hashes are dropped") {
    const char* manifest = R"({
      "versions": [
        {"id": "weird/id value", "name": "x", "ref": "main", "path": "a/b.dll", "sha256": "abc"}
      ]
    })";
    nl::catalog::Catalog catalog;
    std::string error;
    REQUIRE(nl::catalog::ParseManifest(manifest, catalog, &error));
    REQUIRE(catalog.versions.size() == 1);
    CHECK(catalog.versions[0].id == "weird_id_value");
    CHECK(catalog.versions[0].sha256.empty());
    CHECK(catalog.versions[0].published);
}

TEST_CASE("local version folders are picked up and merged") {
    const auto root = TempDir("scan");
    const auto versionsDir = root / "versions";

    nl::catalog::Catalog catalog;
    std::string error;
    REQUIRE(nl::catalog::ParseManifest(kManifest, catalog, &error));

    // release-1.3.0 already listed in the manifest, now also present on disk.
    std::filesystem::create_directories(versionsDir / "release-1.3.0");
    {
        std::ofstream out(versionsDir / "release-1.3.0" / "neverlose.dll", std::ios::binary);
        out << "dll";
    }
    // Fully local build the manifest never heard of.
    std::filesystem::create_directories(versionsDir / "hotfix-42");
    {
        std::ofstream out(versionsDir / "hotfix-42" / "neverlose.dll", std::ios::binary);
        out << "dll";
    }
    // Folder without a DLL must be ignored.
    std::filesystem::create_directories(versionsDir / "empty");

    std::error_code probeEc;
    INFO("versions dir: ", versionsDir.string());
    INFO("dll written: ",
         std::filesystem::is_regular_file(versionsDir / "release-1.3.0" / "neverlose.dll", probeEc));
    INFO("dir is_directory: ", std::filesystem::is_directory(versionsDir, probeEc));

    nl::catalog::ScanLocalVersions(versionsDir, catalog);

    const auto find = [&](const std::string& id) -> const nl::catalog::VersionEntry* {
        for (const auto& v : catalog.versions)
            if (v.id == id) return &v;
        return nullptr;
    };

    REQUIRE(find("release-1.3.0"));
    CHECK(find("release-1.3.0")->Installed());
    REQUIRE(find("hotfix-42"));
    CHECK(find("hotfix-42")->localDll.filename() == "neverlose.dll");
    CHECK_FALSE(find("hotfix-42")->published);
    CHECK(find("empty") == nullptr);

    std::filesystem::remove_all(root);
}

TEST_CASE("populate store keeps selection and last launch by id") {
    nl::catalog::Catalog catalog;
    std::string error;
    REQUIRE(nl::catalog::ParseManifest(kManifest, catalog, &error));
    const auto versionsDir = TempDir("store") / "versions";
    std::filesystem::create_directories(versionsDir / "release-1.3.0");
    {
        std::ofstream out(versionsDir / "release-1.3.0" / "neverlose.dll", std::ios::binary);
        out << "dll";
    }
    nl::catalog::ScanLocalVersions(versionsDir, catalog);

    nl::data::CheatStore store;
    nl::data::CheatInfo existing;
    existing.id = "csgo";
    existing.name = "Counter-Strike: Global Offensive";
    existing.selectedBranch = "nightly";
    nl::data::BranchInfo legacy;
    legacy.id = "nightly";
    legacy.name = "Nightly";
    legacy.lastLaunch = 1234;
    existing.branches.push_back(legacy);
    store.items.push_back(existing);

    nl::catalog::PopulateStore(catalog, store);

    auto* product = store.Find("csgo");
    REQUIRE(product);
    CHECK(product->lifetime);
    REQUIRE(product->branches.size() == catalog.versions.size());
    // "nightly" no longer exists in the catalog, so the installed version wins.
    CHECK(product->selectedBranch == "release-1.3.0");

    nl::data::CheatStore second;
    nl::catalog::PopulateStore(catalog, second);
    REQUIRE(second.Find("csgo"));
    CHECK(second.Find("csgo")->selectedBranch == "release-1.3.0");

    std::filesystem::remove_all(versionsDir.parent_path());
}

TEST_CASE("an empty catalog keeps the branches the store already had") {
    // Regression: a loader started without versions.json used to clear the
    // branch list, which left the card on "Branch: ?" and the Load button dead.
    nl::data::CheatStore store;
    nl::data::CheatInfo info;
    info.id = "csgo";
    info.name = "Counter-Strike: Global Offensive";
    info.selectedBranch = "release";
    info.lifetime = true;
    nl::data::BranchInfo branch;
    branch.id = "release";
    branch.name = "Release";
    branch.lastLaunch = 4242;
    info.branches.push_back(branch);
    store.items.push_back(info);

    const nl::catalog::Catalog empty;
    nl::catalog::PopulateStore(empty, store);

    const auto* product = store.Find("csgo");
    REQUIRE(product);
    REQUIRE(product->branches.size() == 1);
    CHECK(product->branches.front().id == "release");
    CHECK(product->selectedBranch == "release");
    CHECK(product->branches.front().lastLaunch == 4242);
    CHECK(product->lifetime);
}

TEST_CASE("a store without the product still gets one when the catalog is empty") {
    nl::data::CheatStore store;
    const nl::catalog::Catalog empty;
    nl::catalog::PopulateStore(empty, store);

    const auto* product = store.Find("csgo");
    REQUIRE(product);
    CHECK(product->branches.empty());
    CHECK(product->selectedBranch.empty());
}

TEST_CASE("the catalog compiled into the loader is a usable manifest") {
    // A lone injector.exe has no versions.json next to it, so App falls back to
    // this blob. It must parse, and it must list the branch the loader ships.
    const nl::embed::Blob blob = nl::embed::Manifest();
    REQUIRE(blob.data);
    REQUIRE(blob.size > 0);

    nl::catalog::Catalog catalog;
    std::string error;
    const std::string_view text(reinterpret_cast<const char*>(blob.data), blob.size);
    REQUIRE(nl::catalog::ParseManifest(text, catalog, &error));
    CHECK(error.empty());
    CHECK(!catalog.repo.empty());
    REQUIRE_FALSE(catalog.versions.empty());
    CHECK(catalog.versions.front().published);
}
