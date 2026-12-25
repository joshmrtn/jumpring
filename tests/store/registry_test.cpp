#include "store/registry.hpp"

#include "../temp_dir.hpp"
#include "core/error.hpp"
#include "doctest/doctest.h"
#include "platform/platform.hpp"
#include "store/layout.hpp"
#include "store/lock.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using jumpring::ExitCode;
using jumpring::JrError;
using jumpring::load_registry;
using jumpring::ParsedRegistry;
using jumpring::Project;
using jumpring::read_file;
using jumpring::save_new_project;
using jumpring::save_roots;
using jumpring::StoreLayout;
using jumpring::write_file;
using jumpring::WriteLock;

namespace {

const char* const format_line = "#+JR_FORMAT: 1\n";
// A root commit's hash.
std::string hash(char digit) { return std::string().append(40, digit); }

// A new store with the lock held.
struct TestStore {
  void put(const std::string& text) const { write_file(layout.projects, text); }
  [[nodiscard]] std::string text() const { return read_file(layout.projects); }

  // What saving failed with, if it did.
  [[nodiscard]] std::optional<ExitCode> add(const Project& project) const {
    try {
      save_new_project(layout, project, lock);
    } catch (const JrError& error) {
      return error.code();
    }
    return std::nullopt;
  }

  [[nodiscard]] std::optional<ExitCode>
  add_roots(const std::string& name,
            const std::vector<std::string>& roots) const {
    try {
      save_roots(layout, name, roots, lock);
    } catch (const JrError& error) {
      return error.code();
    }
    return std::nullopt;
  }

  TempDir dir;
  StoreLayout layout{dir.path()};
  WriteLock lock{lock_file(layout)};

private:
  // The lock can only be taken once the store exists.
  static fs::path lock_file(const StoreLayout& layout) {
    create_store(layout);
    return layout.lock;
  }
};

} // namespace

TEST_CASE("load_registry reads projects.org") {
  const TestStore store;
  CHECK(load_registry(store.layout).projects.empty());
  CHECK(load_registry(store.layout).findings.empty());

  store.put(std::string(format_line) + "- webapp :: " + hash('a') +
            "\nnot a project\n");
  const ParsedRegistry registry = load_registry(store.layout);
  CHECK(registry.projects ==
        std::vector<Project>{{.name = "webapp", .roots = {hash('a')}}});
  CHECK(registry.findings.size() == 1);
}

TEST_CASE("load_registry throws if there's no projects.org") {
  const TestStore store;
  fs::remove(store.layout.projects);
  // Not an empty registry: then every project would look new.
  CHECK_THROWS_AS(load_registry(store.layout), std::system_error);
}

TEST_CASE("save_new_project adds a line") {
  const TestStore store;
  CHECK(store.add({.name = "webapp", .roots = {hash('a')}}) == std::nullopt);
  CHECK(store.add({.name = "My Docs", .paths = {"~/projects/My Docs"}}) ==
        std::nullopt);
  CHECK(store.text() == std::string(format_line) + "- webapp :: " + hash('a') +
                            "\n- \"My Docs\" :: ~/projects/My Docs\n");
}

TEST_CASE("save_new_project keeps lines that can't be read") {
  const TestStore store;
  store.put("not a project\n- old :: what\n");
  CHECK(store.add({.name = "webapp", .roots = {hash('a')}}) == std::nullopt);
  CHECK(store.text() ==
        "not a project\n- old :: what\n- webapp :: " + hash('a') + "\n");
}

TEST_CASE("save_new_project refuses a name that's taken") {
  const TestStore store;
  const std::string text =
      std::string(format_line) + "- webapp :: " + hash('a') + "\n";
  store.put(text);
  CHECK(store.add({.name = "webapp", .roots = {hash('b')}}) == ExitCode::busy);
  CHECK(store.text() == text);
}

TEST_CASE("save_new_project refuses a repo that another project has") {
  const TestStore store;
  const std::string text = "- webapp :: " + hash('a') + " ~/webapp\n";
  store.put(text);
  Project project = {.name = "other"};
  SUBCASE("by root") { project.roots = {hash('b'), hash('a')}; }
  SUBCASE("by path") { project.paths = {"~/webapp"}; }
  CHECK(store.add(project) == ExitCode::busy);
  CHECK(store.text() == text);
}

TEST_CASE("save_new_project refuses what would read back differently") {
  const TestStore store;
  Project project = {.name = "webapp"};
  SUBCASE("a quote in the name") { project.name = "web \"app\""; }
  SUBCASE("a second line in the name") { project.name = "webapp ::\n- other"; }
  SUBCASE("a root that isn't a full hash") { project.roots = {"abc123"}; }
  SUBCASE("a flag in the path") { project.paths = {"~/a :PRIVATE: b"}; }
  SUBCASE("a hash in the path") { project.paths = {"~/a " + hash('a')}; }
  SUBCASE("a space at the end of the path") { project.paths = {"~/a "}; }
  SUBCASE("a relative path") { project.paths = {"a/b"}; }
  CHECK(store.add(project) == ExitCode::invalid);
  CHECK(store.text() == format_line);
}

TEST_CASE("save_roots adds only the new ones") {
  const TestStore store;
  store.put(std::string(format_line) + "- webapp :: " + hash('a') +
            " ~/webapp\n# mine\n");
  CHECK(store.add_roots("webapp", {hash('a'), hash('b')}) == std::nullopt);
  CHECK(store.text() == std::string(format_line) + "- webapp :: " + hash('a') +
                            ' ' + hash('b') + " ~/webapp\n# mine\n");
}

TEST_CASE("save_roots accepts a project with two lines") {
  const TestStore store;
  // The new root goes on the first line, so it's read before hash('b').
  const std::string second = "\n- webapp :: " + hash('b') + '\n';
  store.put("- webapp :: " + hash('a') + second);
  CHECK(store.add_roots("webapp", {hash('c')}) == std::nullopt);
  CHECK(store.text() == "- webapp :: " + hash('a') + ' ' + hash('c') + second);
}

TEST_CASE("save_roots writes nothing if nothing changed") {
  const TestStore store;
  store.put("- webapp :: " + hash('a') + "\n");
  StoreLayout no_cache = store.layout;
  no_cache.cache = store.dir.path() / "missing"; // makes any write fail
  CHECK_NOTHROW(save_roots(no_cache, "webapp", {hash('a')}, store.lock));
  // Checks that it would.
  CHECK_THROWS_AS(save_roots(no_cache, "webapp", {hash('b')}, store.lock),
                  std::system_error);
}

TEST_CASE("save_roots refuses a new root that another project has") {
  const TestStore store;
  const std::string text = "- webapp :: " + hash('a') +
                           "\n- fork :: " + hash('a') + ' ' + hash('b') + "\n";
  store.put(text);
  CHECK(store.add_roots("webapp", {hash('b')}) == ExitCode::busy);
  CHECK(store.text() == text);
  // They can share one that both have already.
  CHECK(store.add_roots("webapp", {hash('a'), hash('c')}) == std::nullopt);
}

TEST_CASE("save_roots refuses an unknown project or a bad hash") {
  const TestStore store;
  const std::string text = "- webapp :: " + hash('a') + "\n";
  store.put(text);
  CHECK(store.add_roots("other", {hash('b')}) == ExitCode::busy);
  CHECK(store.add_roots("webapp", {"abc123"}) == ExitCode::invalid);
  CHECK(store.text() == text);
}

#ifdef _WIN32 // elsewhere, an open file doesn't hold up the rename
TEST_CASE("saving the registry doesn't undo a change made while it waits") {
  const TestStore store;
  const std::string edited = std::string(format_line) + "# edited by hand\n";

  // std::ifstream doesn't share delete, so the rename has to wait.
  std::ifstream blocker(store.layout.projects);
  REQUIRE(blocker.is_open());
  const std::jthread editor([&] { // joined at the end of the test
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    store.put(edited);
    // Stay in the way for a few more attempts. Otherwise the rename could
    // succeed right after a check that came just before the edit.
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    blocker.close();
  });
  CHECK(store.add({.name = "webapp", .roots = {hash('a')}}) == ExitCode::busy);
  CHECK(store.text() == edited);
}
#endif
