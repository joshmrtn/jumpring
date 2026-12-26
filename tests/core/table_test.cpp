#include "core/table.hpp"

#include "doctest/doctest.h"

using jumpring::Table;
using jumpring::write_table;

TEST_CASE("write_table writes a header and a line per row") {
  const Table table{.name = "items",
                    .fields = {"id", "status", "title"},
                    .rows = {{"A48", "TODO", "Fix the login page"},
                             {"B7Q", "DONE", "Update the docs"}}};
  CHECK(write_table(table) == "items[2]{id\tstatus\ttitle}:\n"
                              "  A48\tTODO\tFix the login page\n"
                              "  B7Q\tDONE\tUpdate the docs\n");
}

TEST_CASE("write_table without rows writes only the header") {
  const Table table{.name = "items", .fields = {"id", "title"}};
  CHECK(write_table(table) == "items[0]{id\ttitle}:\n");
}

TEST_CASE("write_table writes - for a cell without a value") {
  const Table table{.name = "items",
                    .fields = {"id", "priority", "summary"},
                    .rows = {{"A48", "", ""}}};
  CHECK(write_table(table) == "items[1]{id\tpriority\tsummary}:\n"
                              "  A48\t-\t-\n");
}

TEST_CASE("write_table doesn't quote or escape anything") {
  const Table table{.name = "items",
                    .fields = {"id", "title"},
                    .rows = {{"482", R"(Parser: "a, b" [c] {d} \n #5 - e)"}}};
  CHECK(write_table(table) == "items[1]{id\ttitle}:\n"
                              "  482\tParser: \"a, b\" [c] {d} \\n #5 - e\n");
}

TEST_CASE("write_table keeps each row on one line, with its own cells") {
  const Table table{.name = "items",
                    .fields = {"id", "title"},
                    .rows = {{"A48", "a\tb\nc\r\nd\x1B[31m\x7F."}}};
  CHECK(write_table(table) == "items[1]{id\ttitle}:\n"
                              "  A48\ta b c  d [31m .\n");
}

TEST_CASE("write_table writes valid UTF-8") {
  const Table table{.name = "items",
                    .fields = {"id", "title"},
                    .rows = {{"A48", "caf\xC3\xA9 caf\xE9"}}};
  CHECK(write_table(table) == "items[1]{id\ttitle}:\n"
                              "  A48\tcaf\xC3\xA9 caf\xEF\xBF\xBD\n");
}
