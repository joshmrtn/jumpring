#include "core/json.hpp"

#include "doctest/doctest.h"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

using jumpring::Json;
using jumpring::json_string;
using jumpring::parse_json;
using jumpring::ParsedJson;

namespace {

// `value` as JSON without spaces, to compare it with the expected text.
std::string write(const Json& value) {
  switch (value.kind) {
  case Json::Kind::null:
    return "null";
  case Json::Kind::boolean:
    return value.boolean ? "true" : "false";
  case Json::Kind::number:
    return value.text;
  case Json::Kind::string:
    return json_string(value.text);
  case Json::Kind::array:
  case Json::Kind::object:
    break;
  }
  const bool is_object = value.kind == Json::Kind::object;
  std::string result;
  for (std::size_t i = 0; i < value.elements.size(); ++i) {
    result += i == 0 ? "" : ",";
    result += is_object ? json_string(value.keys.at(i)) + ':' : "";
    result += write(value.elements[i]);
  }
  return is_object ? '{' + result + '}' : '[' + result + ']';
}

// What parse_json() makes of `text`: the value, or the error.
std::string read(const std::string& text, std::size_t max_depth = 10) {
  const ParsedJson parsed =
      parse_json(text, {.max_size = 1000, .max_depth = max_depth});
  CHECK(parsed.value.has_value() == parsed.error.empty());
  return parsed.value ? write(*parsed.value) : parsed.error;
}

} // namespace

TEST_CASE("json_string puts quotes around the text") {
  CHECK(json_string("") == R"("")");
  CHECK(json_string("Fix the login page") == R"("Fix the login page")");
}

TEST_CASE("json_string escapes quotes and backslashes") {
  CHECK(json_string(R"(say "hi")") == R"("say \"hi\"")");
  CHECK(json_string(R"(C:\new)") == R"("C:\\new")");
  // Text that looks like an escape is still just text.
  CHECK(json_string(R"(\u0041)") == R"("\\u0041")");
}

TEST_CASE("json_string escapes every control character") {
  CHECK(json_string("a\nb\tc\r\n") == R"("a\nb\tc\r\n")");
  CHECK(json_string("\b\f") == R"("\b\f")");
  // Those without a short escape. The first is a NUL in the middle of the text.
  CHECK(json_string(std::string{'a', '\0', 'b'}) == R"("a\u0000b")");
  CHECK(json_string("\x01\x0F\x10\x1F") == R"("\u0001\u000f\u0010\u001f")");
  for (char c = 0; c < 0x20; ++c) {
    CAPTURE(static_cast<int>(c));
    CHECK(json_string(std::string(1, c)).starts_with("\"\\"));
  }
}

TEST_CASE("json_string leaves other characters alone") {
  // JSON allows a slash and DEL (U+007F) without an escape.
  CHECK(json_string("a/b \x7F") == "\"a/b \x7F\"");
  // é, € and an emoji: 2, 3 and 4 bytes.
  const std::string text = "\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80";
  CHECK(json_string(text) == '"' + text + '"');
}

TEST_CASE("json_string replaces invalid UTF-8") {
  CHECK(json_string("caf\xE9") == "\"caf\xEF\xBF\xBD\"");
  // A character that was cut off doesn't take the closing quote with it.
  CHECK(json_string("\xE2\x82") == "\"\xEF\xBF\xBD\xEF\xBF\xBD\"");
}

TEST_CASE("parse_json reads every kind of value") {
  for (const std::string text :
       {"null", "true", "false", "0", R"("")", R"("text")", "[]", "{}",
        R"([1,"two",[null],{}])", R"({"b":1,"a":{"c":[true,false]}})"}) {
    CHECK(read(text) == text);
  }
}

TEST_CASE("parse_json allows spaces and newlines between the parts") {
  CHECK(read(" \t\r\n1 \t\r\n") == "1");
  CHECK(read("[ ]") == "[]");
  CHECK(read("{\n}") == "{}");
  CHECK(read("{ \"a\" : [ 1 , 2 ] ,\r\n\t\"b\" : null }") ==
        R"({"a":[1,2],"b":null})");
}

TEST_CASE("parse_json keeps numbers as they were written") {
  for (const std::string text : {"-0", "10", "-12.50", "0.001", "1e5", "1E+05",
                                 "2.5e-10", "123456789012345678901234567890"}) {
    CHECK(read(text) == text);
  }
}

TEST_CASE("parse_json resolves the escapes in strings") {
  const auto text_of = [](const std::string& text) {
    const ParsedJson parsed =
        parse_json(text, {.max_size = 100, .max_depth = 0});
    return parsed.value ? parsed.value->text : parsed.error;
  };
  CHECK(text_of(R"("\"\\\/\b\f\n\r\t")") == "\"\\/\b\f\n\r\t");
  CHECK(text_of(R"("C:\\new")") == R"(C:\new)");
  CHECK(text_of(R"("a\u0000b")") == std::string{'a', '\0', 'b'});
  // The last character of each length in UTF-8, and the first of the next one.
  CHECK(text_of(R"("\u007f\u0080")") == "\x7F\xC2\x80");
  CHECK(text_of(R"("\u07FF\u0800")") == "\xDF\xBF\xE0\xA0\x80");
  CHECK(text_of(R"("\uffff\ud800\udc00")") == "\xEF\xBF\xBF\xF0\x90\x80\x80");
  CHECK(text_of(R"("\uDBFF\uDFFF")") == "\xF4\x8F\xBF\xBF");
  CHECK(text_of(R"("\uD83D\uDE00!")") == "\xF0\x9F\x98\x80!"); // an emoji
  // Those around the surrogates.
  CHECK(text_of(R"("\uD7FF\uE000")") == "\xED\x9F\xBF\xEE\x80\x80");
  // Without an escape.
  CHECK(text_of("\"\xC3\xA9 \x7F\"") == "\xC3\xA9 \x7F");
}

TEST_CASE("parse_json rejects what isn't JSON, and says where") {
  const std::vector<std::pair<std::string, std::string>> cases = {
      {"", "expected a value at byte 1"},
      {"  ", "expected a value at byte 3"},
      {"nul", "expected a value at byte 1"},
      {"True", "expected a value at byte 1"},
      {"NaN", "expected a value at byte 1"},
      {"'a'", "expected a value at byte 1"},
      {"// a\n1", "expected a value at byte 1"},
      {"\xEF\xBB\xBF"
       "1", // a byte order mark
       "expected a value at byte 1"},
      {"1 2", "expected nothing more at byte 3"},
      {"nullx", "expected nothing more at byte 5"},
      {std::string{'1', '\0'}, "expected nothing more at byte 2"},
      // Numbers.
      {"+1", "expected a value at byte 1"},
      {".5", "expected a value at byte 1"},
      {"01", "expected nothing more at byte 2"},
      {"0x1", "expected nothing more at byte 2"},
      {"-", "expected a digit at byte 2"},
      {"-a", "expected a digit at byte 2"},
      {"1.", "expected a digit at byte 3"},
      {"1.e5", "expected a digit at byte 3"},
      {"1e", "expected a digit at byte 3"},
      {"1e+", "expected a digit at byte 4"},
      // Arrays and objects.
      {"[", "expected a value at byte 2"},
      {"[1", "expected , or ] at byte 3"},
      {"[1 2]", "expected , or ] at byte 4"},
      {"[1}", "expected , or ] at byte 3"},
      {"[1,]", "expected a value at byte 4"},
      {"[,1]", "expected a value at byte 2"},
      {"]", "expected a value at byte 1"},
      {"{", "expected a key in quotes at byte 2"},
      {"{a:1}", "expected a key in quotes at byte 2"},
      {"{1:1}", "expected a key in quotes at byte 2"},
      {R"({"a"})", "expected : at byte 5"},
      {R"({"a":})", "expected a value at byte 6"},
      {R"({"a":1)", "expected , or } at byte 7"},
      {R"({"a":1,})", "expected a key in quotes at byte 8"},
      // Strings.
      {R"("a)", "expected a closing quote at byte 3"},
      {R"("a\")", "expected a closing quote at byte 5"},
      {"\"a\nb\"", "expected an escape for a control character at byte 3"},
      {"\"a\tb\"", "expected an escape for a control character at byte 3"},
      {R"("\)", "expected a valid escape at byte 2"},
      {R"("\a")", "expected a valid escape at byte 2"},
      {R"("\U0041")", "expected a valid escape at byte 2"},
      {R"("\u12")", "expected four hex digits at byte 4"},
      {R"("\u12g4")", "expected four hex digits at byte 4"},
      {R"("\u+123")", "expected four hex digits at byte 4"},
  };
  for (const auto& [text, error] : cases) {
    CAPTURE(text);
    CHECK(read(text) == error);
  }
}

TEST_CASE("parse_json rejects half a surrogate pair") {
  for (const std::string text :
       {R"("\uD83D")", R"("\uD83Dabcdef")", R"("\uD83D\n")",
        R"("\uD83D\u0041")", R"("\uD83D\uD83D")", R"("\uDE00")",
        R"("\uDE00\uD83D")"}) {
    CAPTURE(text);
    CHECK(read(text) == "expected a whole surrogate pair at byte 2");
  }
}

TEST_CASE("parse_json rejects invalid UTF-8") {
  CHECK(read("\"caf\xE9\"") == "it's not valid UTF-8");
  CHECK(read("\"\xED\xA0\xBD\"") == "it's not valid UTF-8"); // a surrogate
}

TEST_CASE("parse_json limits how deep values are nested") {
  CHECK(read("1", 0) == "1");
  CHECK(read("[]", 0) == "nested deeper than 0 levels at byte 1");
  CHECK(read(R"([{"a":1}])", 2) == R"([{"a":1}])");
  CHECK(read(R"([{"a":[]}])", 2) == "nested deeper than 2 levels at byte 7");
  // Only what's inside each other counts.
  CHECK(read("[[],[],[]]", 2) == "[[],[],[]]");
  CHECK(read(std::string(1000, '['), 10) ==
        "nested deeper than 10 levels at byte 11");
}

TEST_CASE("parse_json limits the size of the text") {
  CHECK(parse_json("[10]", {.max_size = 4, .max_depth = 1}).value);
  const ParsedJson parsed =
      parse_json("[100]", {.max_size = 4, .max_depth = 1});
  CHECK_FALSE(parsed.value);
  CHECK(parsed.error == "it's larger than 4 bytes");
}

TEST_CASE("Json::find looks up a key") {
  const auto parse = [](const std::string& text) {
    return parse_json(text, {.max_size = 100, .max_depth = 5}).value.value();
  };
  const Json object = parse(R"({"a":1,"b":{"c":2},"a":3,"\u0064":null})");
  REQUIRE(object.find("b"));
  CHECK(write(*object.find("b")) == R"({"c":2})");
  // The last one counts, but both are kept.
  REQUIRE(object.find("a"));
  CHECK(write(*object.find("a")) == "3");
  CHECK(object.keys == std::vector<std::string>{"a", "b", "a", "d"});
  // null is a value too.
  REQUIRE(object.find("d"));
  CHECK(object.find("d")->kind == Json::Kind::null);
  CHECK(object.find("c") == nullptr);

  CHECK(parse("{}").find("a") == nullptr);
  CHECK(parse(R"(["a"])").find("a") == nullptr);
  CHECK(parse(R"("a")").find("a") == nullptr);
}
