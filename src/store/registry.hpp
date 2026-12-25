#pragma once

#include "core/registry.hpp"
#include "store/layout.hpp"
#include "store/lock.hpp"

#include <string>
#include <vector>

namespace jumpring {

// Reads projects.org. Needs no lock: the file is replaced as a whole. Throws
// std::system_error if it can't be read, also if it doesn't exist:
// create_store() creates it.
ParsedRegistry load_registry(const StoreLayout& store);

// Both functions below change the file as it is now, not as it was loaded, so
// changes made since then are kept. They check the new text before writing it:
// it must read back with this change and no other, and no new warnings. If it
// doesn't, they throw JrError with ExitCode::invalid and leave the file as it
// was.
//
// They throw JrError with ExitCode::busy if another program changes the file
// during this: the lock doesn't keep out editors or git. And std::system_error
// if reading or writing fails.

// Adds a project. Throws JrError with ExitCode::busy if there's one with that
// name, or with one of its roots or paths: it was added after the caller
// looked.
void save_new_project(const StoreLayout& store, const Project& project,
                      const WriteLock& lock);

// Adds root commits to the project called `name`. Writes nothing if it has all
// of them. Throws JrError with ExitCode::busy if there's no such project, or if
// another one has a root that this one doesn't: the file was changed after the
// caller looked.
void save_roots(const StoreLayout& store, const std::string& name,
                const std::vector<std::string>& roots, const WriteLock& lock);

} // namespace jumpring
