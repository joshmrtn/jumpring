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
  const std::string_view text = "See #A48,\nthen #b7qm2d9x.";
  const auto mentions = jumpring::find_mentions(text);
  REQUIRE(mentions.size() == 2);
  CHECK(mentions[0].position == 4);
  CHECK(mentions[0].handle == "A48");
  CHECK(mentions[1].position == 15);
  CHECK(mentions[1].handle == "b7qm2d9x");
}

TEST_CASE("A mention is 3 to 8 characters that an ID can have") {
  CHECK(found("#A4") == "");
  CHECK(found("#A48K7QZ2") == "A48K7QZ2");
  CHECK(found("#A48K7QZ2X") == "");
  CHECK(found("#include #define #TODO") == ""); // I, L, O and U
  CHECK(found("#A48_x #A48o") == "");
  CHECK(found("# A48 #+A48 #") == "");
}

TEST_CASE("A number is never a mention") {
  CHECK(found("#142 #1420 #123ABCDE") == "");
  CHECK(found("#14A") == "14A");
}

TEST_CASE("Punctuation can be next to a mention") {
  CHECK(found("(#A48) \"#B7Q\", #C3D's #E5F-ish") == "A48 B7Q C3D E5F");
  CHECK(found("\u201c#A48\u201d\u2014#B7Q\u2014") == "A48 B7Q");
  CHECK(found("*#A48* #B7Q/#C3D") == "A48 B7Q");
}

TEST_CASE("A # inside a word, an address or an entity is no mention") {
  CHECK(found("C#A48 x_#A48 ##A48 &#xAB;") == "");
  CHECK(found("https://example.com/page#A48 https://example.com/#A48") == "");
}

TEST_CASE("A link's target has no mentions, but its text can") {
  CHECK(found("[[#A48]] [[file:a.org::#A48]]") == "");
  CHECK(found("[[#A48][see #B7Q]] #C3D") == "B7Q C3D");
  CHECK(found("[[#A48") == "A48");
  CHECK(found("[[#A48][foo") == "A48");
  CHECK(found("[[file:my\nnotes.org::#A48]] #B7Q") == "B7Q");
  CHECK(found("[[file:a\\]b::#A48]] #B7Q") == "B7Q");
}

TEST_CASE("Inline code has no mentions") {
  CHECK(found("=#FFF= ~#FFF~ #A48") == "A48");
  CHECK(found("(=#FFF=), '~#FFF~'. *=#FFF=*") == "");
  CHECK(found("=a ~#FFF= #A48~") == "A48");
  CHECK(found("=x[[= #A48 =]]=") == "A48");
  CHECK(found("** =#FFF= #A48") == "A48");
}

TEST_CASE("Inline code starts and ends as in org") {
  CHECK(found("a=#A48= [=#A48=]") == "A48 A48");
  CHECK(found("= #A48 =") == "A48");
  CHECK(found("=#A48") == "A48");
  CHECK(found("=a= #A48 =b=") == "A48");
  CHECK(found("=a=#FFF= #A48") == "A48"); // the 2nd = has a # after it
}

TEST_CASE("Inline code can go on over lines, but not past a paragraph") {
  CHECK(found("=a\nb\n#FFF= #A48") == "A48");
  CHECK(found("=a\r\n#FFF=\r\n#A48") == "A48");
  CHECK(found("1. =a\n   #FFF=") == "");
  CHECK(found("=a\n\n#A48=") == "A48");
  CHECK(found("=a\n- #A48=") == "A48");
  CHECK(found("=a\n2) #A48=") == "A48");
  CHECK(found("=a\n** #A48=") == "A48");
  CHECK(found("** =a\n#A48=") == "A48");
  CHECK(found("=a\n| #A48= |") == "A48");
  CHECK(found("=a\n#+begin_quote\n#A48=\n#+end_quote") == "A48");
  CHECK(found("=a\n: b\n#A48=") == "A48");
}

TEST_CASE("Code blocks have no mentions") {
  CHECK(found("#+begin_src css\n#FFF\n\n#FFF\n#+end_src\n#A48") == "A48");
  CHECK(found("  #+BEGIN_EXAMPLE\r\n#FFF\r\n  #+end_example\r\n#A48") == "A48");
  CHECK(found("#+begin_export html\n#FFF\n#+end_export") == "");
  CHECK(found("#+begin_src\n#FFF\n#+end_example\n#FFF\n#+end_src") == "");
  CHECK(found(": #FFF\n  : #FFF\n#A48") == "A48");
}

TEST_CASE("Other blocks and lines can have mentions") {
  CHECK(found("#+begin_quote\n#A48\n#+end_quote") == "A48");
  CHECK(found("- : #A48\n:#B7Q") == "A48 B7Q");
}

TEST_CASE("A block without its end line is ordinary text") {
  CHECK(found("#+begin_src\n#A48 =#FFF=\n") == "A48");
  CHECK(found("#+begin_src\n#A48\n** Next\n#+end_src") == "A48");
}

TEST_CASE("Inline code can fill a link's text or a table cell") {
  CHECK(found("[[https://a.b][=#FFF=]] #A48") == "A48");
  CHECK(found("[[https://a.b][c =a]] #A48= x") == "A48");
  CHECK(found("|=#FFF=|#A48|") == "A48");
  CHECK(found("| =a | #A48= |") == "A48");
}

TEST_CASE("Inline code can be in italic, underlined or struck-through text") {
  CHECK(found("/=#FFF=/ _=#FFF=_ +=#FFF=+") == "");
}

TEST_CASE("A web address has no mentions, whatever is before the #") {
  CHECK(found("https://a.org/Foo_(bar)#A48 #B7Q") == "B7Q");
  CHECK(found("<https://a.org/?q=#A48> #B7Q") == "B7Q");
}

TEST_CASE("Letters with accents are part of a word") {
  CHECK(found("#caf\u00e9 \u00e9#A48 #A48\u0436") == "");
}

TEST_CASE("A block's end line has nothing after its name") {
  CHECK(found("#+begin_src css\n#+end_src x\n#FFF\n#+end_src") == "");
}
