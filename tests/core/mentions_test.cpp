#include "core/mentions.hpp"

#include "doctest/doctest.h"

#include <string>
#include <string_view>

using jumpring::Mention;

namespace {

// The handles in `text`, so a failing CHECK prints them.
std::string found(std::string_view text) {
  std::string joined;
  for (const Mention& mention : jumpring::find_mentions(text)) {
    joined += joined.empty() ? "" : " ";
    joined += mention.handle;
  }
  return joined;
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
  CHECK(found("\u201c#A4K\u201d\u2014#B7Q\u2014") == "A4K B7Q");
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
  CHECK(found("a=#A4K= [=#A4K=]") == "A4K A4K");
  CHECK(found("= #A4K =") == "A4K");
  CHECK(found("=#A4K") == "A4K");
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
  CHECK(found("- : #A4K\n:#B7Q") == "A4K B7Q");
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
