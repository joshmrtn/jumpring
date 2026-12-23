#include "core/validate.hpp"

#include "core/graph.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>

namespace jumpring {
namespace {

std::string text(const Id& id) { return std::string(id.text()); }

// The command that removes a dependency.
std::string remove_command(const Id& item, const Id& need) {
  return "jr dep " + text(item) + " rm " + text(need);
}

// Whether org moves this date, instead of leaving the item done. As in org, a
// date in [...] or with a repeater of 0 doesn't repeat.
bool repeats(const std::optional<Timestamp>& time) {
  return time && time->active && time->repeater && time->repeater->every.n != 0;
}

bool repeats(const Item& item) {
  return repeats(item.scheduled) || repeats(item.deadline);
}

// Checks one item, and adds what's wrong with it to `findings`.
struct Check {
  const Item& item;
  const Snapshot& snapshot;
  std::vector<Finding>& findings;

  void run() {
    if (item.title.empty()) {
      add(Severity::error, "no-title", "", "no title",
          "write one in the heading");
    }
    if (item.kind == Kind::note &&
        (item.status == Status::todo || item.status == Status::done)) {
      add(Severity::error, "note-status", "", "a note can't be TODO or DONE",
          "remove the keyword from the heading, or :KIND: note to make it a "
          "TODO");
    }
    for (const Id& need : item.needs) {
      check_need(need);
    }
    check_paths();
  }

  // `subject` is what the problem is about, apart from the item. With the code
  // and the item's ID it makes up the key.
  void add(Severity severity, const std::string& code,
           const std::string& subject, std::string message, std::string fix) {
    findings.push_back({.severity = severity,
                        .key = code + ' ' + text(item.id) +
                               (subject.empty() ? "" : ' ' + subject),
                        .item = item.id,
                        .message = std::move(message),
                        .fix = std::move(fix)});
  }

  void check_need(const Id& need) {
    const std::string needs = "needs " + text(need);
    const std::string fix = "run: " + remove_command(item.id, need);

    if (item.kind == Kind::note) {
      add(Severity::error, "note-needs", text(need),
          needs + ", but a note can't need anything", fix);
    }

    // One code for all of these: a dependency that's broken in another way
    // than before isn't a new problem.
    const auto bad = [&](const std::string& why) {
      add(Severity::error, "bad-dependency", text(need), needs + why, fix);
    };
    const Item* const needed = snapshot.find(need);
    if (need == item.id) {
      bad(", which is the item itself");
    } else if (needed == nullptr) {
      // The unreadable file has a finding of its own.
      if (!snapshot.is_unreadable(need)) {
        bad(", which doesn't exist");
      }
    } else if (needed->kind == Kind::note) {
      bad(", a note, which is never done");
    } else if (repeats(*needed)) {
      bad(", which repeats, so it's never done");
    } else if (item.status == Status::todo &&
               needed->status == Status::dropped) {
      add(Severity::warning, "needs-dropped", text(need),
          needs + ", which is dropped", fix);
    } else if (item.status == Status::done && needed->status == Status::todo) {
      add(Severity::warning, "done-needs-open", text(need),
          "done, but still " + needs + ", which is open",
          fix + ", or: jr reopen " + text(item.id));
    }
  }

  // A path without a project is in the item's only one.
  void check_paths() {
    if (item.projects.size() == 1) {
      return;
    }
    for (const FilePath& file : item.files) {
      if (file.kind == FilePath::Kind::repo_relative) {
        const std::string path = file.text();
        add(Severity::error, "bare-path", path,
            "can't tell which project " + path + " is in: the item has " +
                (item.projects.empty() ? "none" : "more than one"),
            "put the project's name in front, like infra:src/auth/");
      }
    }
  }
};

// Adds a finding for each dependency between the items of `group`, one of
// graph.cycles(). One finding per cycle wouldn't do: there can be too many to
// list, and leaving some out could make a new one show up when another is
// broken. Then a write that helps would look like it adds a problem.
void add_cycles(const std::vector<Id>& group, const Graph& graph,
                std::vector<Finding>& findings) {
  struct Link {
    Id item;
    Id need;
  };
  std::vector<Link> links; // in the order of `group`
  for (const Id& id : group) {
    for (const Id& need : graph.needs(id)) {
      if (need != id && std::ranges::binary_search(group, need)) {
        links.push_back({.item = id, .need = need});
      }
    }
  }

  std::string message;
  // Every item has a link, so with one each, they form a single cycle.
  const bool single = links.size() == group.size();
  if (single) {
    for (const Id& id :
         graph.would_cycle(links.front().item, links.front().need)) {
      message += (message.empty() ? "cycle: " : " -> ") + text(id);
    }
  } else {
    const Id* previous = nullptr;
    for (const Link& link : links) {
      if (previous != nullptr && *previous == link.item) {
        message += ", " + text(link.need);
      } else {
        message += (message.empty() ? "overlapping cycles: " : "; ") +
                   text(link.item) + " needs " + text(link.need);
      }
      previous = &link.item;
    }
  }

  std::string fix;
  for (const Link& link : links) {
    if (!fix.empty()) {
      fix += ", ";
    }
    fix += remove_command(link.item, link.need);
  }
  fix = (single ? "run one of: "
                : "run some of these, until no cycle is left: ") +
        fix;

  for (const Link& link : links) {
    findings.push_back(
        {.severity = Severity::error,
         .key = "cycle " + text(link.item) + ' ' + text(link.need),
         .item = link.item,
         .message = message,
         .fix = fix});
  }
}

} // namespace

std::vector<Finding> validate(const Snapshot& snapshot) {
  std::vector<Finding> findings;
  for (const Item& item : snapshot.items()) {
    Check{.item = item, .snapshot = snapshot, .findings = findings}.run();
  }
  const Graph graph(snapshot.items());
  for (const std::vector<Id>& group : graph.cycles()) {
    add_cycles(group, graph, findings);
  }
  return findings;
}

} // namespace jumpring
