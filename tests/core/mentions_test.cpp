#include "core/mentions.hpp"

#include "core/id.hpp"
#include "core/prefix_table.hpp"
#include "doctest/doctest.h"

#include <string>
#include <string_view>
#include <vector>

using jumpring::ExpandedMentions;
using jumpring::Id;
using jumpring::Leak;
using jumpring::Mention;
using jumpring::PrefixTable;

namespace {

// The handles, so a failing CHECK prints them.
std::string handles(const std::vector<Mention>& mentions) {
  std::string joined;
  for (const Mention& mention : mentions) {
    joined += joined.empty() ? "" : " ";
    joined += mention.handle;
  }
  return joined;
}

std::string found(std::string_view text) {
  return handles(jumpring::find_mentions(text));
}

// The leaks in `text`, as they were typed.
std::string leaked(std::string_view text, const PrefixTable& ids) {
  std::string joined;
  for (const Leak& leak : jumpring::find_leaks(text, ids)) {
    joined += joined.empty() ? "" : " ";
    joined += leak.text;
  }
  return joined;
}

// Two of the IDs start with C3K.
PrefixTable some_ids() {
  return PrefixTable(
      {Id::parse("A4K7QZ2M").value(), Id::parse("B7QM2D9X").value(),
       Id::parse("C3K00000").value(), Id::parse("C3KZZZZZ").value()});
}

} // namespace

TEST_CASE("find_mentions gives the place of each mention, in order") {
  const std::string_view text = "See #A4K,\nthen #b7qm2d9x.";
  const auto mentions = jumpring::find_mentions(text);
  REQUIRE(mentions.size() == 2);
  CHECK(mentions[0].position == 4);
  CHECK(mentions[0].handle == "A4K");
  CHECK(mentions[1].position == 15);
  CHECK(mentions[1].handle == "b7qm2d9x");
}

TEST_CASE("A mention is 3 to 8 characters that an ID can have") {
  CHECK(found("#A4") == "");
  CHECK(found("#A4K7QZ2M") == "A4K7QZ2M");
  CHECK(found("#A4K7QZ2MX") == "");
  CHECK(found("#include #define #TODO") == ""); // I, L, O and U
  CHECK(found("#A4K_x #A4Ko") == "");
  CHECK(found("# A4K #+A4K #") == "");
}

TEST_CASE("A color or a number is never a mention") {
  CHECK(found("#FFF #fff #00FF00 #A48C #11223344") == "");
  CHECK(found("#add #dead #A48K7QZ2") == ""); // only the first 3 count
  CHECK(found("#142 #1420") == "");
  CHECK(found("#14K #FFG #KFF") == "14K FFG KFF");
}

TEST_CASE("Punctuation can be next to a mention") {
  CHECK(found("(#A4K) \"#B7Q\", #C3K's #E5K-ish") == "A4K B7Q C3K E5K");
  CHECK(found("\u201c#A4K\u201d #B7Q\u2014") == "A4K B7Q");
  CHECK(found("*#A4K* #B7Q/#C3K") == "A4K B7Q");
}

TEST_CASE("A # inside a word, an address or an entity is no mention") {
  CHECK(found("C#A4K x_#A4K ##A4K &#xAB;") == "");
  CHECK(found("https://example.com/page#A4K https://example.com/#A4K") == "");
}

TEST_CASE("A link's target has no mentions, but its text can") {
  CHECK(found("[[#A4K]] [[file:a.org::#A4K]]") == "");
  CHECK(found("[[#A4K][see #B7Q]] #C3K") == "B7Q C3K");
  CHECK(found("[[#A4K") == "A4K");
  CHECK(found("[[#A4K][foo") == "A4K");
  CHECK(found("[[file:my\nnotes.org::#A4K]] #B7Q") == "B7Q");
  CHECK(found("[[file:a\\]b::#A4K]] #B7Q") == "B7Q");
}

TEST_CASE("Inline code has no mentions") {
  CHECK(found("=#CSS= ~#CSS~ #A4K") == "A4K");
  CHECK(found("(=#CSS=), '~#CSS~'. *=#CSS=*") == "");
  CHECK(found("=a ~#CSS= #A4K~") == "A4K");
  CHECK(found("=x[[= #A4K =]]=") == "A4K");
  CHECK(found("** =#CSS= #A4K") == "A4K");
}

TEST_CASE("Inline code starts and ends as in org") {
  CHECK(found("a=x #A4K= [=x #A4K=]") == "A4K A4K");
  CHECK(found("= #A4K =") == "A4K");
  CHECK(found("=x #A4K") == "A4K");
  CHECK(found("=a= #A4K =b=") == "A4K");
  CHECK(found("=a=#CSS= #A4K") == "A4K"); // the 2nd = has a # after it
}

TEST_CASE("Inline code can go on over lines, but not past a paragraph") {
  CHECK(found("=a\nb\n#CSS= #A4K") == "A4K");
  CHECK(found("=a\r\n#CSS=\r\n#A4K") == "A4K");
  CHECK(found("1. =a\n   #CSS=") == "");
  CHECK(found("=a\n\n#A4K=") == "A4K");
  CHECK(found("=a\n- #A4K=") == "A4K");
  CHECK(found("=a\n2) #A4K=") == "A4K");
  CHECK(found("=a\n** #A4K=") == "A4K");
  CHECK(found("** =a\n#A4K=") == "A4K");
  CHECK(found("=a\n| #A4K= |") == "A4K");
  CHECK(found("=a\n#+begin_quote\n#A4K=\n#+end_quote") == "A4K");
  CHECK(found("=a\n: b\n#A4K=") == "A4K");
}

TEST_CASE("Code blocks have no mentions") {
  CHECK(found("#+begin_src css\n#CSS\n\n#CSS\n#+end_src\n#A4K") == "A4K");
  CHECK(found("  #+BEGIN_EXAMPLE\r\n#CSS\r\n  #+end_example\r\n#A4K") == "A4K");
  CHECK(found("#+begin_export html\n#CSS\n#+end_export") == "");
  CHECK(found("#+begin_src\n#CSS\n#+end_example\n#CSS\n#+end_src") == "");
  CHECK(found(": #CSS\n  : #CSS\n#A4K") == "A4K");
}

TEST_CASE("Other blocks and lines can have mentions") {
  CHECK(found("#+begin_quote\n#A4K\n#+end_quote") == "A4K");
  CHECK(found("- : #A4K\n:x #B7Q") == "A4K B7Q");
}

TEST_CASE("A block without its end line is ordinary text") {
  CHECK(found("#+begin_src\n#A4K =#CSS=\n") == "A4K");
  CHECK(found("#+begin_src\n#A4K\n** Next\n#+end_src") == "A4K");
}

TEST_CASE("Inline code can fill a link's text or a table cell") {
  CHECK(found("[[https://a.b][=#CSS=]] #A4K") == "A4K");
  CHECK(found("[[https://a.b][c =a]] #A4K= x") == "A4K");
  CHECK(found("|=#CSS=|#A4K|") == "A4K");
  CHECK(found("| =a | #A4K= |") == "A4K");
}

TEST_CASE("Inline code can be in italic, underlined or struck-through text") {
  CHECK(found("/=#CSS=/ _=#CSS=_ +=#CSS=+") == "");
}

TEST_CASE("A web address has no mentions, whatever is before the #") {
  CHECK(found("https://a.org/Foo_(bar)#A4K #B7Q") == "B7Q");
  CHECK(found("<https://a.org/?q=#A4K> #B7Q") == "B7Q");
}

TEST_CASE("Letters with accents are part of a word") {
  CHECK(found("#cav\u00e9 \u00e9#A4K #A4K\u0436") == "");
}

TEST_CASE("A block's end line has nothing after its name") {
  CHECK(found("#+begin_src css\n#+end_src x\n#CSS\n#+end_src") == "");
}

TEST_CASE("expand_mentions writes full IDs, and changes nothing else") {
  const std::string_view text =
      "#A4K, #b7qm\r\n\n| #a4k |  =#A4K= C#A4K\t#c3kz";
  const ExpandedMentions result = jumpring::expand_mentions(text, some_ids());
  CHECK(result.text == "#A4K7QZ2M, #B7QM2D9X\r\n\n| #A4K7QZ2M |  =#A4K= "
                       "C#A4K\t#C3KZZZZZ");
  CHECK(handles(result.expanded) == "A4K b7qm a4k c3kz");
  CHECK(result.unresolved.empty());
}

TEST_CASE("expand_mentions leaves what isn't exactly one item") {
  const std::string_view text = "#C3K #perf #PERF2222 #A4K";
  const ExpandedMentions result = jumpring::expand_mentions(text, some_ids());
  CHECK(result.text == "#C3K #perf #PERF2222 #A4K7QZ2M");
  CHECK(handles(result.expanded) == "A4K");
  CHECK(handles(result.unresolved) == "C3K perf PERF2222");
}

TEST_CASE("expand_mentions doesn't count a full ID as expanded") {
  const ExpandedMentions result =
      jumpring::expand_mentions("#A4K7QZ2M #a4k7qz2m", some_ids());
  CHECK(result.text == "#A4K7QZ2M #A4K7QZ2M");
  CHECK(result.expanded.empty());
  CHECK(result.unresolved.empty());
}

TEST_CASE("A mention is a word of its own, so nothing is right before the #") {
  CHECK(found("see#A4K see:#A4K see-#A4K #A4K,#B7Q x.#C3K") == "A4K");
  CHECK(found("file:a.org::#A4K <file:my notes.org::#A4K>") == "");
  CHECK(found("`#A4K` =#A4K \u2014#A4K [[x]]#A4K") == "");
  CHECK(found("a #A4K\n#B7Q\t#C3K") == "A4K B7Q C3K");
}

TEST_CASE("Opening brackets, quotes and stars can be before a mention") {
  CHECK(found("(#A4K) [#B7Q] {#C3K} \"#E5K\" '#G7H'") == "A4K B7Q C3K E5K G7H");
  CHECK(found("\u201c#A4K\u201d \u2018#B7Q\u2019 (*#C3K*)") == "A4K B7Q C3K");
  CHECK(found("url(#A4K) find(\"#B7Q\") a*#C3K") == "");
}

TEST_CASE("find_leaks gives the place and the items of each leak, in order") {
  const PrefixTable ids = some_ids();
  const std::string_view text = "// see #a4k\nB7QM2D9X, #C3K";
  const std::vector<Leak> leaks = jumpring::find_leaks(text, ids);
  REQUIRE(leaks.size() == 3);
  CHECK(leaks[0].position == 7);
  CHECK(leaks[0].text == "#a4k");
  REQUIRE(leaks[0].items.size() == 1);
  CHECK(leaks[0].items.front().text() == "A4K7QZ2M");
  CHECK(leaks[1].position == 12);
  CHECK(leaks[1].text == "B7QM2D9X");
  CHECK(leaks[1].items.size() == 1);
  CHECK(leaks[2].position == 22);
  CHECK(leaks[2].text == "#C3K");
  CHECK(leaks[2].items.size() == 2);
}

TEST_CASE("find_leaks finds a handle that isn't a word of its own") {
  const PrefixTable ids = some_ids();
  CHECK(leaked("fix#A4K url(#A4K) ##A4K a.org::#A4K", ids) ==
        "#A4K #A4K #A4K #A4K");
  CHECK(leaked("#A4K's #A4K-old #A4K_old #A4K\u00e9 #A4K#B7Q", ids) ==
        "#A4K #A4K #A4K #A4K #A4K #B7Q");
}

TEST_CASE("find_leaks looks inside code, links and web addresses") {
  const PrefixTable ids = some_ids();
  CHECK(leaked("=#A4K= ~#A4K~ `#A4K`\n: #A4K", ids) == "#A4K #A4K #A4K #A4K");
  CHECK(leaked("#+begin_src c\n// #A4K\n#+end_src", ids) == "#A4K");
  CHECK(leaked("[[#A4K][x]] https://example.org/#A4K", ids) == "#A4K #A4K");
}

TEST_CASE("find_leaks finds a full ID anywhere, with or without a #") {
  const PrefixTable ids = some_ids();
  CHECK(leaked("A4K7QZ2M a4k7qz2m #A4K7QZ2M", ids) ==
        "A4K7QZ2M a4k7qz2m #A4K7QZ2M");
  CHECK(leaked("items/A4K7QZ2M.org my_A4K7QZ2M_x xA4K7QZ2Mx", ids) ==
        "A4K7QZ2M A4K7QZ2M A4K7QZ2M");
  CHECK(leaked("#A4K7QZ2Mx", ids) == "#A4K7QZ2M");
}

TEST_CASE("find_leaks leaves what stands for no item") {
  const PrefixTable ids = some_ids();
  CHECK(leaked("", ids) == "");
  CHECK(leaked("#", ids) == "");
  CHECK(leaked("A4K #A4 #A4Kold #A4K7QZ2 A4K7QZ2 #G7H G7HZZZZZ", ids) ==
        "#A4K7QZ2");
  CHECK(leaked("#A4K A4K7QZ2M", PrefixTable({})) == "");
}

TEST_CASE("find_leaks takes a color for an ID only if it's a full one") {
  const PrefixTable ids({Id::parse("FFF7QZ2M").value()});
  CHECK(leaked("#FFF #fff7 #142", ids) == "");
  CHECK(leaked("#FFF7QZ2M FFF7QZ2M", ids) == "#FFF7QZ2M FFF7QZ2M");
}
