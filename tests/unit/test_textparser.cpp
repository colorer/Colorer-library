#include <catch2/catch_amalgamated.hpp>
#include <vector>
#include "colorer/HrcLibrary.h"
#include "colorer/LineSource.h"
#include "colorer/Region.h"
#include "colorer/RegionHandler.h"
#include "colorer/Scheme.h"
#include "colorer/TextParser.h"
#include "colorer/handlers/LineRegionsCompactSupport.h"
#include "colorer/utils/FileSystems.h"
#include "colorer/xml/XmlInputSource.h"

namespace {

struct RegionHit
{
  int start = 0;
  int end = 0;
  UnicodeString name;
  size_t line = 0;
};

struct SchemeEvent
{
  bool enter = false;
  size_t line = 0;
  int start = 0;
  int end = 0;
  UnicodeString scheme;
};

class CollectHandler : public RegionHandler
{
 public:
  std::vector<RegionHit> hits;
  std::vector<SchemeEvent> schemes;

  void addRegion(size_t lno, UnicodeString* /*line*/, int sx, int ex, const Region* region) override
  {
    hits.push_back({sx, ex, region->getName(), lno});
  }

  void enterScheme(size_t lno, UnicodeString* /*line*/, int sx, int ex, const Region* /*region*/,
                   const Scheme* scheme) override
  {
    schemes.push_back({true, lno, sx, ex, *scheme->getName()});
  }

  void leaveScheme(size_t lno, UnicodeString* /*line*/, int sx, int ex, const Region* /*region*/,
                   const Scheme* scheme) override
  {
    schemes.push_back({false, lno, sx, ex, *scheme->getName()});
  }
};

class SingleLineSource : public LineSource
{
 public:
  explicit SingleLineSource(UnicodeString line) : line_(std::move(line)) {}

  UnicodeString* getLine(size_t lno) override
  {
    return lno == 0 ? &line_ : nullptr;
  }

 private:
  UnicodeString line_;
};

class RepeatLineSource : public LineSource
{
 public:
  explicit RepeatLineSource(UnicodeString line) : line_(std::move(line)) {}

  UnicodeString* getLine(size_t /*lno*/) override { return &line_; }

  void startJob(size_t /*lno*/) override { ++jobs; }

  void endJob(size_t /*lno*/) override { --jobs; }

  int jobs = 0;

 private:
  UnicodeString line_;
};

class JobHandler : public CollectHandler
{
 public:
  void startParsing(size_t /*lno*/) override { ++depth; }

  void endParsing(size_t /*lno*/) override { --depth; }

  void clearLine(size_t lno, UnicodeString* /*line*/) override { cleared = lno; }

  int depth = 0;
  size_t cleared = static_cast<size_t>(-1);
};

class InvalidatingLineSource : public LineSource
{
 public:
  explicit InvalidatingLineSource(std::vector<UnicodeString> lines) : lines_(std::move(lines)) {}

  UnicodeString* getLine(size_t lno) override
  {
    if (lno >= lines_.size()) {
      return nullptr;
    }
    current_ = lines_[lno];
    return &current_;
  }

 private:
  std::vector<UnicodeString> lines_;
  UnicodeString current_;
};

std::vector<RegionHit> parseLine(HrcLibrary& lib, const UnicodeString& type_name, const UnicodeString& line,
                                 bool chunk_long_lines = false)
{
  auto* file_type = lib.getFileType(type_name);
  REQUIRE(file_type != nullptr);
  REQUIRE(file_type->getBaseScheme() != nullptr);

  SingleLineSource source(line);
  CollectHandler handler;
  TextParser parser;
  parser.setFileType(file_type);
  parser.setLineSource(&source);
  parser.setRegionHandler(&handler);
  parser.setChunkLongLines(chunk_long_lines);
  parser.parse(0, 1, TextParser::TextParseMode::TPM_CACHE_OFF);
  return handler.hits;
}

struct ParseResult
{
  std::vector<RegionHit> hits;
  std::vector<SchemeEvent> schemes;
};

ParseResult parseLines(HrcLibrary& lib, const UnicodeString& type_name, std::vector<UnicodeString> lines,
                       TextParser::TextParseMode mode)
{
  auto* file_type = lib.getFileType(type_name);
  REQUIRE(file_type != nullptr);
  REQUIRE(file_type->getBaseScheme() != nullptr);

  const auto num = static_cast<int>(lines.size());
  InvalidatingLineSource source(std::move(lines));
  CollectHandler handler;
  TextParser parser;
  parser.setFileType(file_type);
  parser.setLineSource(&source);
  parser.setRegionHandler(&handler);
  parser.parse(0, num, mode);
  return {std::move(handler.hits), std::move(handler.schemes)};
}

bool regionOnLine(const std::vector<RegionHit>& hits, size_t line, const UnicodeString& name)
{
  for (const auto& hit : hits) {
    if (hit.line == line && hit.end > hit.start && hit.name.compare(name) == 0) {
      return true;
    }
  }
  return false;
}

bool leftScheme(const std::vector<SchemeEvent>& events, size_t line, const UnicodeString& name)
{
  for (const auto& event : events) {
    if (!event.enter && event.line == line && event.scheme.compare(name) == 0) {
      return true;
    }
  }
  return false;
}

int schemeBalance(const std::vector<SchemeEvent>& events)
{
  int balance = 0;
  for (const auto& event : events) {
    balance += event.enter ? 1 : -1;
  }
  return balance;
}

}  // namespace

TEST_CASE("Keyword matching still works with lazy line lowercase", "[textparser]")
{
  auto hrc_path = fs::path(__FILE__).parent_path() / "data" / "type_kwcase.hrc";
  XmlInputSource input(UnicodeString(hrc_path.c_str()));
  HrcLibrary lib;
  lib.loadSource(&input);

  SECTION("case-sensitive keywords match only the stored case")
  {
    const auto hits = parseLine(lib, UnicodeString("kw_sensitive"), UnicodeString(u"If if"));
    REQUIRE(hits.size() == 1);
    REQUIRE(hits[0].start == 0);
    REQUIRE(hits[0].end == 2);
    REQUIRE(hits[0].name.compare(UnicodeString("kw_sensitive:Keyword")) == 0);
  }

  SECTION("ignorecase keywords match both cases")
  {
    const auto hits = parseLine(lib, UnicodeString("kw_ignore"), UnicodeString(u"If if"));
    REQUIRE(hits.size() == 2);
    REQUIRE(hits[0].start == 0);
    REQUIRE(hits[0].end == 2);
    REQUIRE(hits[1].start == 3);
    REQUIRE(hits[1].end == 5);
    REQUIRE(hits[0].name.compare(UnicodeString("kw_ignore:Keyword")) == 0);
    REQUIRE(hits[1].name.compare(UnicodeString("kw_ignore:Keyword")) == 0);
  }

  SECTION("lowercase is built even if ignorecase keywords are not first")
  {
    const auto hits = parseLine(lib, UnicodeString("kw_mixed"), UnicodeString(u"If Then if then"));
    REQUIRE(hits.size() == 3);
    REQUIRE(hits[0].start == 0);
    REQUIRE(hits[0].end == 2);
    REQUIRE(hits[0].name.compare(UnicodeString("kw_mixed:Kw")) == 0);
    REQUIRE(hits[1].start == 3);
    REQUIRE(hits[1].end == 7);
    REQUIRE(hits[1].name.compare(UnicodeString("kw_mixed:KwI")) == 0);
    REQUIRE(hits[2].start == 11);
    REQUIRE(hits[2].end == 15);
    REQUIRE(hits[2].name.compare(UnicodeString("kw_mixed:KwI")) == 0);
  }
}

TEST_CASE("Block end copies the start line only when it uses backtrace", "[textparser]")
{
  auto hrc_path = fs::path(__FILE__).parent_path() / "data" / "type_block.hrc";
  XmlInputSource input(UnicodeString(hrc_path.c_str()));
  HrcLibrary lib;
  lib.loadSource(&input);

  SECTION("quoted string without \\y still finds the end")
  {
    const auto hits = parseLine(lib, UnicodeString("bl_quote"), UnicodeString(u"'ab'"));
    REQUIRE(hits.size() == 1);
    REQUIRE(hits[0].start == 1);
    REQUIRE(hits[0].end == 3);
    REQUIRE(hits[0].name.compare(UnicodeString("bl_quote:Content")) == 0);
  }

  SECTION("named \\y closes with the same quote as start")
  {
    const auto hits = parseLine(lib, UnicodeString("bl_yquote"), UnicodeString(u"'ab'\"cd\""));
    REQUIRE(hits.size() == 2);
    REQUIRE(hits[0].start == 1);
    REQUIRE(hits[0].end == 3);
    REQUIRE(hits[0].name.compare(UnicodeString("bl_yquote:Content")) == 0);
    REQUIRE(hits[1].start == 5);
    REQUIRE(hits[1].end == 7);
    REQUIRE(hits[1].name.compare(UnicodeString("bl_yquote:Content")) == 0);
  }

  SECTION("multiline \\y still sees the start line after getLine invalidates it")
  {
    const auto result = parseLines(lib, UnicodeString("bl_here"),
                                    {UnicodeString(u"<<END"), UnicodeString(u"foo"), UnicodeString(u"END")},
                                    TextParser::TextParseMode::TPM_CACHE_OFF);
    REQUIRE(result.hits.size() == 1);
    REQUIRE(result.hits[0].start == 0);
    REQUIRE(result.hits[0].end == 3);
    REQUIRE(result.hits[0].name.compare(UnicodeString("bl_here:Content")) == 0);
    REQUIRE_FALSE(result.schemes.empty());
    REQUIRE(result.schemes.front().enter);
    bool left_on_end = false;
    for (const auto& event : result.schemes) {
      if (!event.enter && event.line == 2 && event.start == 0 && event.end == 3) {
        left_on_end = true;
      }
    }
    REQUIRE(left_on_end);
  }

  SECTION("cached multiline \\y keeps the start-line copy")
  {
    const auto result = parseLines(lib, UnicodeString("bl_here"),
                                    {UnicodeString(u"<<END"), UnicodeString(u"foo"), UnicodeString(u"END")},
                                    TextParser::TextParseMode::TPM_CACHE_UPDATE);
    REQUIRE(result.hits.size() == 1);
    bool left_on_end = false;
    for (const auto& event : result.schemes) {
      if (!event.enter && event.line == 2 && event.end == 3) {
        left_on_end = true;
      }
    }
    REQUIRE(left_on_end);
  }
}

TEST_CASE("Inherit virtual substitution still maps schemes", "[textparser]")
{
  auto hrc_path = fs::path(__FILE__).parent_path() / "data" / "type_virtual.hrc";
  XmlInputSource input(UnicodeString(hrc_path.c_str()));
  HrcLibrary lib;
  lib.loadSource(&input);

  SECTION("empty virtual stack uses the inherited scheme as-is")
  {
    const auto hits = parseLine(lib, UnicodeString("virt_plain"), UnicodeString(u"foo bar"));
    REQUIRE(hits.size() == 1);
    REQUIRE(hits[0].start == 0);
    REQUIRE(hits[0].end == 3);
    REQUIRE(hits[0].name.compare(UnicodeString("virt_plain:BaseKw")) == 0);
  }

  SECTION("virtual replaces the target scheme")
  {
    const auto hits = parseLine(lib, UnicodeString("virt_subst"), UnicodeString(u"foo bar"));
    REQUIRE(hits.size() == 1);
    REQUIRE(hits[0].start == 4);
    REQUIRE(hits[0].end == 7);
    REQUIRE(hits[0].name.compare(UnicodeString("virt_subst:AltKw")) == 0);
  }

  SECTION("virtual replaces a block scheme")
  {
    const auto hits = parseLine(lib, UnicodeString("virt_block"), UnicodeString(u"[bar]"));
    REQUIRE(hits.size() == 1);
    REQUIRE(hits[0].start == 1);
    REQUIRE(hits[0].end == 4);
    REQUIRE(hits[0].name.compare(UnicodeString("virt_block:AltKw")) == 0);
  }

  SECTION("cached multiline block keeps the virtual substitution")
  {
    auto* file_type = lib.getFileType(UnicodeString("virt_block"));
    REQUIRE(file_type != nullptr);
    REQUIRE(file_type->getBaseScheme() != nullptr);

    InvalidatingLineSource source({UnicodeString(u"["), UnicodeString(u"bar"), UnicodeString(u"]")});
    CollectHandler handler;
    TextParser parser;
    parser.setFileType(file_type);
    parser.setLineSource(&source);
    parser.setRegionHandler(&handler);
    parser.parse(0, 1, TextParser::TextParseMode::TPM_CACHE_UPDATE);
    parser.parse(1, 2, TextParser::TextParseMode::TPM_CACHE_READ);

    REQUIRE(handler.hits.size() == 1);
    REQUIRE(handler.hits[0].start == 0);
    REQUIRE(handler.hits[0].end == 3);
    REQUIRE(handler.hits[0].name.compare(UnicodeString("virt_block:AltKw")) == 0);
  }
}

TEST_CASE("Inherited keyword lists flatten and merge without changing matches", "[textparser]")
{
  auto hrc_path = fs::path(__FILE__).parent_path() / "data" / "type_kwmerge.hrc";
  XmlInputSource input(UnicodeString(hrc_path.c_str()));
  HrcLibrary lib;
  lib.loadSource(&input);

  SECTION("two-level inherit still finds the inner keyword")
  {
    const auto hits = parseLine(lib, UnicodeString("kw_nested"), UnicodeString(u"foo x"));
    REQUIRE(hits.size() == 1);
    REQUIRE(hits[0].start == 0);
    REQUIRE(hits[0].end == 3);
    REQUIRE(hits[0].name.compare(UnicodeString("kw_nested:Inner")) == 0);
  }

  SECTION("the first inherited list wins a duplicate word")
  {
    const auto hits = parseLine(lib, UnicodeString("kw_join"), UnicodeString(u"echo"));
    REQUIRE(hits.size() == 1);
    REQUIRE(hits[0].start == 0);
    REQUIRE(hits[0].end == 4);
    REQUIRE(hits[0].name.compare(UnicodeString("kw_join:First")) == 0);
  }

  SECTION("a longer word from a later list still matches")
  {
    const auto hits = parseLine(lib, UnicodeString("kw_join"), UnicodeString(u"echolong aa bb"));
    REQUIRE(hits.size() == 3);
    REQUIRE(hits[0].name.compare(UnicodeString("kw_join:Second")) == 0);
    REQUIRE(hits[0].start == 0);
    REQUIRE(hits[0].end == 8);
    REQUIRE(hits[1].name.compare(UnicodeString("kw_join:First")) == 0);
    REQUIRE(hits[1].start == 9);
    REQUIRE(hits[1].end == 11);
    REQUIRE(hits[2].name.compare(UnicodeString("kw_join:Second")) == 0);
    REQUIRE(hits[2].start == 12);
    REQUIRE(hits[2].end == 14);
  }

  SECTION("a regexp between keyword lists is not skipped")
  {
    const auto hits = parseLine(lib, UnicodeString("kw_split"), UnicodeString(u"hello ho hi"));
    REQUIRE(hits.size() == 3);
    REQUIRE(hits[0].name.compare(UnicodeString("kw_split:Re")) == 0);
    REQUIRE(hits[0].start == 0);
    REQUIRE(hits[0].end == 5);
    REQUIRE(hits[1].name.compare(UnicodeString("kw_split:Kw2")) == 0);
    REQUIRE(hits[1].start == 6);
    REQUIRE(hits[1].end == 8);
    REQUIRE(hits[2].name.compare(UnicodeString("kw_split:Kw")) == 0);
    REQUIRE(hits[2].start == 9);
    REQUIRE(hits[2].end == 11);
  }
}

TEST_CASE("tryParseLine accepts content edits and rejects block-boundary edits", "[textparser]")
{
  auto hrc_path = fs::path(__FILE__).parent_path() / "data" / "type_tryline.hrc";
  XmlInputSource input(UnicodeString(hrc_path.c_str()));
  HrcLibrary lib;
  lib.loadSource(&input);
  auto* file_type = lib.getFileType(UnicodeString("try_line"));
  REQUIRE(file_type != nullptr);
  REQUIRE(file_type->getBaseScheme() != nullptr);

  InvalidatingLineSource source(
      {UnicodeString(u"int a"), UnicodeString(u"/*"), UnicodeString(u" cmt"), UnicodeString(u"*/"),
       UnicodeString(u"int b")});
  CollectHandler handler;
  TextParser parser;
  parser.setFileType(file_type);
  parser.setLineSource(&source);
  parser.setRegionHandler(&handler);
  parser.parse(0, 5, TextParser::TextParseMode::TPM_CACHE_UPDATE);

  SECTION("content inside a comment keeps the scheme stack")
  {
    REQUIRE(parser.tryParseLine(2));
  }

  SECTION("closing the comment on a middle line changes the stack")
  {
    InvalidatingLineSource closed(
        {UnicodeString(u"int a"), UnicodeString(u"/*"), UnicodeString(u" cmt */"),
         UnicodeString(u"*/"), UnicodeString(u"int b")});
    parser.setLineSource(&closed);
    REQUIRE_FALSE(parser.tryParseLine(2));
  }
}

TEST_CASE("Chunked cache updates keep searchLine covering the right block", "[textparser]")
{
  auto hrc_path = fs::path(__FILE__).parent_path() / "data" / "type_tryline.hrc";
  XmlInputSource input(UnicodeString(hrc_path.c_str()));
  HrcLibrary lib;
  lib.loadSource(&input);
  auto* file_type = lib.getFileType(UnicodeString("try_line"));
  REQUIRE(file_type != nullptr);
  REQUIRE(file_type->getBaseScheme() != nullptr);

  constexpr int kBlocks = 40;
  std::vector<UnicodeString> lines;
  lines.reserve(static_cast<size_t>(kBlocks) * 4);
  for (int i = 0; i < kBlocks; i++) {
    lines.emplace_back(u"int x");
    lines.emplace_back(u"/*");
    lines.emplace_back(u" cmt");
    lines.emplace_back(u"*/");
  }
  const int n = static_cast<int>(lines.size());
  const int last_cmt = (kBlocks - 1) * 4 + 2;

  InvalidatingLineSource source(std::move(lines));
  CollectHandler handler;
  TextParser parser;
  parser.setFileType(file_type);
  parser.setLineSource(&source);
  parser.setRegionHandler(&handler);

  int pos = 0;
  while (pos < n) {
    const int chunk = n - pos < 3 ? n - pos : 3;
    pos = parser.parse(pos, chunk, TextParser::TextParseMode::TPM_CACHE_UPDATE) + 1;
  }

  SECTION("tryParseLine still matches the stack in an early and a late comment")
  {
    REQUIRE(parser.tryParseLine(2));
    REQUIRE(parser.tryParseLine(last_cmt));
    REQUIRE(parser.tryParseLine(0));
  }

  SECTION("CACHE_READ after warming to EOF still colors the first line")
  {
    handler.hits.clear();
    parser.parse(0, 1, TextParser::TextParseMode::TPM_CACHE_READ);
    REQUIRE_FALSE(handler.hits.empty());
    REQUIRE(handler.hits.front().name.compare(UnicodeString("try_line:Kw")) == 0);
  }

  SECTION("CACHE_READ of a late comment after a jump to line 0 stays in that block")
  {
    handler.hits.clear();
    parser.parse(0, 1, TextParser::TextParseMode::TPM_CACHE_READ);
    handler.hits.clear();
    parser.parse(last_cmt, 1, TextParser::TextParseMode::TPM_CACHE_READ);
    REQUIRE_FALSE(handler.hits.empty());
    REQUIRE(handler.hits.front().name.compare(UnicodeString("try_line:Cmt")) == 0);
  }
}

TEST_CASE("Parse cache covers a line past the old 27-bit sentinel", "[textparser]")
{
  auto hrc_path = fs::path(__FILE__).parent_path() / "data" / "type_kwcase.hrc";
  XmlInputSource input(UnicodeString(hrc_path.c_str()));
  HrcLibrary lib;
  lib.loadSource(&input);
  auto* file_type = lib.getFileType(UnicodeString("kw_sensitive"));
  REQUIRE(file_type != nullptr);

  // Root eline used to be 0x7FFFFFF. The next line was reported as past the cache.
  constexpr int kLine = 0x7FFFFFF + 1;
  RepeatLineSource source(UnicodeString(u"If"));
  JobHandler handler;
  TextParser parser;
  parser.setFileType(file_type);
  parser.setLineSource(&source);
  parser.setRegionHandler(&handler);

  const int stop = parser.parse(kLine, 1, TextParser::TextParseMode::TPM_CACHE_UPDATE);
  REQUIRE(stop == kLine);
  REQUIRE(handler.cleared == static_cast<size_t>(kLine));
  REQUIRE(handler.hits.size() == 1);
  REQUIRE(handler.hits[0].line == static_cast<size_t>(kLine));
  REQUIRE(handler.hits[0].name.compare(UnicodeString("kw_sensitive:Keyword")) == 0);
  REQUIRE(handler.depth == 0);
  REQUIRE(source.jobs == 0);

  handler.hits.clear();
  handler.cleared = static_cast<size_t>(-1);
  const int again = parser.parse(kLine, 1, TextParser::TextParseMode::TPM_CACHE_READ);
  REQUIRE(again == kLine);
  REQUIRE(handler.cleared == static_cast<size_t>(kLine));
  REQUIRE(handler.hits.size() == 1);
  REQUIRE(handler.depth == 0);
  REQUIRE(source.jobs == 0);
}

TEST_CASE("Long lines keep coloring past the maxBlockSize window", "[textparser]")
{
  auto hrc_path = fs::path(__FILE__).parent_path() / "data" / "type_longline.hrc";
  XmlInputSource input(UnicodeString(hrc_path.c_str()));
  HrcLibrary lib;
  lib.loadSource(&input);

  UnicodeString prefix;
  for (int i = 0; i < 1100; i++) {
    prefix.append(' ');
  }

  SECTION("by default the rest of the line after one window is skipped")
  {
    UnicodeString line = prefix;
    line.append(UnicodeString(u"If"));
    const auto hits = parseLine(lib, UnicodeString("long_line"), line);
    REQUIRE(hits.empty());
  }

  SECTION("keyword after the first 1000 characters is still matched")
  {
    UnicodeString line = prefix;
    line.append(UnicodeString(u"If"));
    const auto hits = parseLine(lib, UnicodeString("long_line"), line, true);
    REQUIRE(hits.size() == 1);
    REQUIRE(hits[0].start == 1100);
    REQUIRE(hits[0].end == 1102);
    REQUIRE(hits[0].name.compare(UnicodeString("long_line:Keyword")) == 0);
  }

  SECTION("regexp after the first 1000 characters is still matched")
  {
    UnicodeString line = prefix;
    line.append(UnicodeString(u"Zzz"));
    const auto hits = parseLine(lib, UnicodeString("long_line"), line, true);
    REQUIRE(hits.size() == 1);
    REQUIRE(hits[0].start == 1100);
    REQUIRE(hits[0].end == 1103);
    REQUIRE(hits[0].name.compare(UnicodeString("long_line:Keyword")) == 0);
  }
}

TEST_CASE("close-nested end closes blocks left open inside it", "[textparser]")
{
  auto hrc_path = fs::path(__FILE__).parent_path() / "data" / "type_closenested.hrc";
  XmlInputSource input(UnicodeString(hrc_path.c_str()));
  HrcLibrary lib;
  lib.loadSource(&input);

  const std::vector<UnicodeString> py_lines = {UnicodeString(u"```python"), UnicodeString(u"x = \"\"\""),
                                               UnicodeString(u"```"), UnicodeString(u"# heading")};

  SECTION("an unclosed python string stops at the closing fence")
  {
    const auto result = parseLines(lib, UnicodeString("cn_py"), py_lines, TextParser::TextParseMode::TPM_CACHE_OFF);
    REQUIRE(schemeBalance(result.schemes) == 0);
    REQUIRE(regionOnLine(result.hits, 1, UnicodeString("cn_py:Kw")));
    REQUIRE(leftScheme(result.schemes, 2, UnicodeString("cn_py:pystr")));
    REQUIRE(leftScheme(result.schemes, 2, UnicodeString("cn_py:py")));
    REQUIRE_FALSE(regionOnLine(result.hits, 2, UnicodeString("cn_py:Str")));
    REQUIRE_FALSE(regionOnLine(result.hits, 3, UnicodeString("cn_py:Str")));
    REQUIRE_FALSE(regionOnLine(result.hits, 3, UnicodeString("cn_py:Kw")));
  }

  SECTION("content-priority low alone still lets the nested string swallow the file")
  {
    const auto result =
        parseLines(lib, UnicodeString("cn_open"), py_lines, TextParser::TextParseMode::TPM_CACHE_OFF);
    REQUIRE_FALSE(leftScheme(result.schemes, 2, UnicodeString("cn_open:py")));
    REQUIRE(regionOnLine(result.hits, 3, UnicodeString("cn_open:Str")));
  }

  SECTION("a javascript backtick and the fence tying at column 0")
  {
    const auto result = parseLines(lib, UnicodeString("cn_js"),
                                   {UnicodeString(u"```js"), UnicodeString(u"`"), UnicodeString(u"```"),
                                    UnicodeString(u"tail")},
                                   TextParser::TextParseMode::TPM_CACHE_OFF);
    REQUIRE(schemeBalance(result.schemes) == 0);
    REQUIRE(leftScheme(result.schemes, 2, UnicodeString("cn_js:jstr")));
    REQUIRE(leftScheme(result.schemes, 2, UnicodeString("cn_js:js")));
    REQUIRE_FALSE(regionOnLine(result.hits, 3, UnicodeString("cn_js:Str")));
  }

  SECTION("direct content does not consume the closing fence")
  {
    const auto result = parseLines(lib, UnicodeString("cn_eat"),
                                   {UnicodeString(u"```"), UnicodeString(u"code"), UnicodeString(u"```"),
                                    UnicodeString(u"tail")},
                                   TextParser::TextParseMode::TPM_CACHE_OFF);
    REQUIRE(schemeBalance(result.schemes) == 0);
    REQUIRE(regionOnLine(result.hits, 1, UnicodeString("cn_eat:Kw")));
    REQUIRE(leftScheme(result.schemes, 2, UnicodeString("cn_eat:eat")));
    REQUIRE_FALSE(regionOnLine(result.hits, 2, UnicodeString("cn_eat:Str")));
    REQUIRE_FALSE(regionOnLine(result.hits, 3, UnicodeString("cn_eat:Kw")));
  }

  SECTION("a mid-line barrier colors the prefix and not the suffix")
  {
    const auto hits = parseLine(lib, UnicodeString("cn_script"), UnicodeString(u"<script>foo </script>bar"));
    REQUIRE(hits.size() == 1);
    REQUIRE(hits[0].start == 8);
    REQUIRE(hits[0].end == 11);
    REQUIRE(hits[0].name.compare(UnicodeString("cn_script:Kw")) == 0);
  }

  SECTION("an inner end before the barrier still closes that block")
  {
    const auto hits = parseLine(lib, UnicodeString("cn_script"), UnicodeString(u"<script>\"ok\"</script>bar"));
    bool saw_str = false;
    for (const auto& hit : hits) {
      if (hit.name.compare(UnicodeString("cn_script:Str")) == 0) {
        saw_str = true;
        REQUIRE(hit.start >= 9);
        REQUIRE(hit.end <= 11);
      }
      REQUIRE(hit.name.compare(UnicodeString("cn_script:Kw")) != 0);
    }
    REQUIRE(saw_str);
  }

  SECTION("an escaped quote does not keep the barrier from closing the string")
  {
    const auto hits =
        parseLine(lib, UnicodeString("cn_script"), UnicodeString(u"<script>\"a \\\" </script>bar"));
    bool saw_str = false;
    for (const auto& hit : hits) {
      if (hit.name.compare(UnicodeString("cn_script:Str")) == 0) {
        saw_str = true;
        REQUIRE(hit.start < 14);
      }
      if (hit.name.compare(UnicodeString("cn_script:Kw")) == 0) {
        REQUIRE(hit.start < 14);
      }
    }
    REQUIRE(saw_str);
  }

  SECTION("the outer barrier closes an inner barrier and the block inside it")
  {
    const auto result = parseLines(lib, UnicodeString("cn_nest"), {UnicodeString(u"{[\"unclosed}X")},
                                   TextParser::TextParseMode::TPM_CACHE_OFF);
    REQUIRE(schemeBalance(result.schemes) == 0);
    REQUIRE(regionOnLine(result.hits, 0, UnicodeString("cn_nest:Str")));
    REQUIRE(leftScheme(result.schemes, 0, UnicodeString("cn_nest:nstr")));
    REQUIRE(leftScheme(result.schemes, 0, UnicodeString("cn_nest:ninner")));
    REQUIRE(leftScheme(result.schemes, 0, UnicodeString("cn_nest:nmid")));
    REQUIRE_FALSE(regionOnLine(result.hits, 0, UnicodeString("cn_nest:Mid")));
  }

  SECTION("an inner barrier closes only itself")
  {
    const auto result = parseLines(lib, UnicodeString("cn_nest"), {UnicodeString(u"{[ok]X}")},
                                   TextParser::TextParseMode::TPM_CACHE_OFF);
    REQUIRE(schemeBalance(result.schemes) == 0);
    REQUIRE(regionOnLine(result.hits, 0, UnicodeString("cn_nest:Kw")));
    REQUIRE(regionOnLine(result.hits, 0, UnicodeString("cn_nest:Mid")));
    REQUIRE(leftScheme(result.schemes, 0, UnicodeString("cn_nest:ninner")));
    REQUIRE(leftScheme(result.schemes, 0, UnicodeString("cn_nest:nmid")));
  }

  SECTION("two barriers starting at the same column let the outer one win")
  {
    const auto result = parseLines(lib, UnicodeString("cn_tie"), {UnicodeString(u"ABfooZtail")},
                                   TextParser::TextParseMode::TPM_CACHE_OFF);
    REQUIRE(schemeBalance(result.schemes) == 0);
    REQUIRE(regionOnLine(result.hits, 0, UnicodeString("cn_tie:Kw")));
    REQUIRE(leftScheme(result.schemes, 0, UnicodeString("cn_tie:tinner")));
    REQUIRE(leftScheme(result.schemes, 0, UnicodeString("cn_tie:tmid")));
    for (const auto& hit : result.hits) {
      if (hit.name.compare(UnicodeString("cn_tie:Kw")) == 0) {
        REQUIRE(hit.end <= 6);
      }
    }
  }

  SECTION("a $-anchored inner end does not treat a mid-line barrier as EOL")
  {
    const auto result = parseLines(lib, UnicodeString("cn_eol"), {UnicodeString(u"<script>#x 1</script>")},
                                   TextParser::TextParseMode::TPM_CACHE_OFF);
    REQUIRE(schemeBalance(result.schemes) == 0);
    REQUIRE(leftScheme(result.schemes, 0, UnicodeString("cn_eol:pre")));
    REQUIRE(leftScheme(result.schemes, 0, UnicodeString("cn_eol:body")));
    REQUIRE_FALSE(regionOnLine(result.hits, 0, UnicodeString("cn_eol:EndReg")));
    bool saw_one = false;
    for (const auto& hit : result.hits) {
      if (hit.name.compare(UnicodeString("cn_eol:Tok")) == 0 && hit.start == 11 && hit.end == 12) {
        saw_one = true;
      }
    }
    REQUIRE(saw_one);
  }

  SECTION("an inner end overlapping a mid-line barrier loses to the barrier")
  {
    const auto result = parseLines(lib, UnicodeString("cn_eol"), {UnicodeString(u"<script>!ab</script>")},
                                   TextParser::TextParseMode::TPM_CACHE_OFF);
    REQUIRE(schemeBalance(result.schemes) == 0);
    REQUIRE(leftScheme(result.schemes, 0, UnicodeString("cn_eol:pre")));
    REQUIRE(leftScheme(result.schemes, 0, UnicodeString("cn_eol:body")));
    REQUIRE_FALSE(regionOnLine(result.hits, 0, UnicodeString("cn_eol:EndReg")));
    REQUIRE(regionOnLine(result.hits, 0, UnicodeString("cn_eol:Tok")));
  }
}

TEST_CASE("close-nested end keeps backtrace across cached lines", "[textparser]")
{
  auto hrc_path = fs::path(__FILE__).parent_path() / "data" / "type_closenested.hrc";
  XmlInputSource input(UnicodeString(hrc_path.c_str()));
  HrcLibrary lib;
  lib.loadSource(&input);

  const std::vector<UnicodeString> lines = {UnicodeString(u"````py"), UnicodeString(u"\"\"\""),
                                            UnicodeString(u"```"), UnicodeString(u"````"),
                                            UnicodeString(u"done")};

  SECTION("a shorter fence does not close, and the matching fence does")
  {
    const auto result = parseLines(lib, UnicodeString("cn_y"), lines, TextParser::TextParseMode::TPM_CACHE_OFF);
    REQUIRE(schemeBalance(result.schemes) == 0);
    REQUIRE(regionOnLine(result.hits, 2, UnicodeString("cn_y:Str")));
    REQUIRE(leftScheme(result.schemes, 3, UnicodeString("cn_y:ystr")));
    REQUIRE(leftScheme(result.schemes, 3, UnicodeString("cn_y:ybody")));
    REQUIRE_FALSE(regionOnLine(result.hits, 3, UnicodeString("cn_y:Str")));
    REQUIRE_FALSE(regionOnLine(result.hits, 4, UnicodeString("cn_y:Str")));
  }

  SECTION("chunked cache updates resume inside the nested block")
  {
    auto* file_type = lib.getFileType(UnicodeString("cn_y"));
    REQUIRE(file_type != nullptr);
    InvalidatingLineSource source(lines);
    CollectHandler handler;
    TextParser parser;
    parser.setFileType(file_type);
    parser.setLineSource(&source);
    parser.setRegionHandler(&handler);

    int pos = 0;
    const int n = static_cast<int>(lines.size());
    while (pos < n) {
      pos = parser.parse(pos, 1, TextParser::TextParseMode::TPM_CACHE_UPDATE) + 1;
    }
    REQUIRE(leftScheme(handler.schemes, 3, UnicodeString("cn_y:ybody")));
    REQUIRE_FALSE(regionOnLine(handler.hits, 4, UnicodeString("cn_y:Str")));

    handler.hits.clear();
    parser.parse(2, 1, TextParser::TextParseMode::TPM_CACHE_READ);
    REQUIRE(regionOnLine(handler.hits, 2, UnicodeString("cn_y:Str")));

    handler.hits.clear();
    handler.schemes.clear();
    parser.parse(3, 1, TextParser::TextParseMode::TPM_CACHE_READ);
    REQUIRE(leftScheme(handler.schemes, 3, UnicodeString("cn_y:ystr")));
    REQUIRE(leftScheme(handler.schemes, 3, UnicodeString("cn_y:ybody")));
    REQUIRE_FALSE(regionOnLine(handler.hits, 3, UnicodeString("cn_y:Str")));
  }

  SECTION("recursive close-nested blocks keep independent backtraces")
  {
    const std::vector<UnicodeString> rec_lines = {UnicodeString(u"````md"), UnicodeString(u"```py"),
                                                  UnicodeString(u"\"\"\"open"), UnicodeString(u"````"),
                                                  UnicodeString(u"after")};
    const auto result =
        parseLines(lib, UnicodeString("cn_rec"), rec_lines, TextParser::TextParseMode::TPM_CACHE_OFF);
    REQUIRE(schemeBalance(result.schemes) == 0);
    REQUIRE(leftScheme(result.schemes, 3, UnicodeString("cn_rec:rstr")));
    int rbody_leaves = 0;
    for (const auto& event : result.schemes) {
      if (!event.enter && event.line == 3 && event.scheme.compare(UnicodeString("cn_rec:rbody")) == 0) {
        rbody_leaves++;
      }
    }
    REQUIRE(rbody_leaves == 2);
    REQUIRE_FALSE(regionOnLine(result.hits, 3, UnicodeString("cn_rec:Str")));
    REQUIRE_FALSE(regionOnLine(result.hits, 4, UnicodeString("cn_rec:Str")));

    auto* rec_type = lib.getFileType(UnicodeString("cn_rec"));
    REQUIRE(rec_type != nullptr);
    InvalidatingLineSource source(rec_lines);
    CollectHandler handler;
    TextParser parser;
    parser.setFileType(rec_type);
    parser.setLineSource(&source);
    parser.setRegionHandler(&handler);
    for (int i = 0; i < static_cast<int>(rec_lines.size()); i++) {
      parser.parse(i, 1, TextParser::TextParseMode::TPM_CACHE_UPDATE);
    }
    handler.hits.clear();
    handler.schemes.clear();
    parser.parse(3, 1, TextParser::TextParseMode::TPM_CACHE_READ);
    REQUIRE(leftScheme(handler.schemes, 3, UnicodeString("cn_rec:rstr")));
    int cached_rbody_leaves = 0;
    for (const auto& event : handler.schemes) {
      if (!event.enter && event.line == 3 && event.scheme.compare(UnicodeString("cn_rec:rbody")) == 0) {
        cached_rbody_leaves++;
      }
    }
    REQUIRE(cached_rbody_leaves == 2);
  }
}

TEST_CASE("tryParseLine notices a close-nested end appearing or disappearing", "[textparser]")
{
  auto hrc_path = fs::path(__FILE__).parent_path() / "data" / "type_closenested.hrc";
  XmlInputSource input(UnicodeString(hrc_path.c_str()));
  HrcLibrary lib;
  lib.loadSource(&input);
  auto* file_type = lib.getFileType(UnicodeString("cn_py"));
  REQUIRE(file_type != nullptr);

  InvalidatingLineSource source({UnicodeString(u"```python"), UnicodeString(u"\"\"\""), UnicodeString(u"text"),
                                  UnicodeString(u"```"), UnicodeString(u"after")});
  CollectHandler handler;
  TextParser parser;
  parser.setFileType(file_type);
  parser.setLineSource(&source);
  parser.setRegionHandler(&handler);
  parser.parse(0, 5, TextParser::TextParseMode::TPM_CACHE_UPDATE);

  SECTION("an edit inside the nested block keeps the stack")
  {
    REQUIRE(parser.tryParseLine(2));
  }

  SECTION("replacing the closing fence changes the stack")
  {
    InvalidatingLineSource opened({UnicodeString(u"```python"), UnicodeString(u"\"\"\""), UnicodeString(u"text"),
                                    UnicodeString(u"nope"), UnicodeString(u"after")});
    parser.setLineSource(&opened);
    REQUIRE_FALSE(parser.tryParseLine(3));
  }

  SECTION("inserting the closing fence inside the nested block changes the stack")
  {
    InvalidatingLineSource closed({UnicodeString(u"```python"), UnicodeString(u"\"\"\""), UnicodeString(u"```"),
                                    UnicodeString(u"```"), UnicodeString(u"after")});
    parser.setLineSource(&closed);
    REQUIRE_FALSE(parser.tryParseLine(2));
  }

  SECTION("re-parsing the unchanged closing fence keeps the stack")
  {
    REQUIRE(parser.tryParseLine(3));
  }

  SECTION("mid-line close-nested edit notices stack changes")
  {
    auto* script_type = lib.getFileType(UnicodeString("cn_script"));
    REQUIRE(script_type != nullptr);
    InvalidatingLineSource initial(
        {UnicodeString(u"<script>"), UnicodeString(u"\"abc</script>"), UnicodeString(u"after")});
    CollectHandler script_handler;
    TextParser script_parser;
    script_parser.setFileType(script_type);
    script_parser.setLineSource(&initial);
    script_parser.setRegionHandler(&script_handler);
    script_parser.parse(0, 3, TextParser::TextParseMode::TPM_CACHE_UPDATE);

    REQUIRE(script_parser.tryParseLine(1));

    InvalidatingLineSource edited(
        {UnicodeString(u"<script>"), UnicodeString(u"\"abc"), UnicodeString(u"after")});
    script_parser.setLineSource(&edited);
    REQUIRE_FALSE(script_parser.tryParseLine(1));
  }
}

TEST_CASE("LineRegionsCompactSupport stays balanced when close-nested force-closes", "[textparser]")
{
  auto hrc_path = fs::path(__FILE__).parent_path() / "data" / "type_closenested.hrc";
  XmlInputSource input(UnicodeString(hrc_path.c_str()));
  HrcLibrary lib;
  lib.loadSource(&input);
  auto* file_type = lib.getFileType(UnicodeString("cn_py"));
  REQUIRE(file_type != nullptr);

  const std::vector<UnicodeString> lines = {UnicodeString(u"```python"), UnicodeString(u"x = \"\"\""),
                                            UnicodeString(u"```"), UnicodeString(u"# heading")};
  LineRegionsCompactSupport support;
  support.resize(lines.size());
  support.setFirstLine(0);
  InvalidatingLineSource source(lines);
  TextParser parser;
  parser.setFileType(file_type);
  parser.setLineSource(&source);
  parser.setRegionHandler(&support);
  parser.parse(0, static_cast<int>(lines.size()), TextParser::TextParseMode::TPM_CACHE_OFF);

  auto nonempty = [](const LineRegion* head, const UnicodeString& name) {
    for (const LineRegion* lr = head; lr != nullptr; lr = lr->next) {
      if (lr->region != nullptr && lr->end > lr->start && lr->region->getName().compare(name) == 0) {
        return true;
      }
    }
    return false;
  };

  REQUIRE_FALSE(nonempty(support.getLineRegions(2), UnicodeString("cn_py:Str")));
  REQUIRE_FALSE(nonempty(support.getLineRegions(3), UnicodeString("cn_py:Str")));
  REQUIRE_FALSE(nonempty(support.getLineRegions(3), UnicodeString("cn_py:Kw")));
}

TEST_CASE("close-nested force-close emits a zero-width pair end", "[textparser]")
{
  auto hrc_path = fs::path(__FILE__).parent_path() / "data" / "type_closenested.hrc";
  XmlInputSource input(UnicodeString(hrc_path.c_str()));
  HrcLibrary lib;
  lib.loadSource(&input);

  const UnicodeString pair_end(u"def:PairEnd");
  auto pairEndsOn = [&](const std::vector<RegionHit>& hits, size_t line) {
    std::vector<RegionHit> found;
    for (const auto& hit : hits) {
      if (hit.line == line && hit.name.compare(pair_end) == 0) {
        found.push_back(hit);
      }
    }
    return found;
  };

  SECTION("an unclosed quote does not take the fence pair")
  {
    const std::vector<UnicodeString> lines = {UnicodeString(u"```python"),
                                              UnicodeString(u"x = \"\"\"never closed"),
                                              UnicodeString(u"```")};
    const auto result = parseLines(lib, UnicodeString("cn_pair"), lines, TextParser::TextParseMode::TPM_CACHE_OFF);
    const auto ends = pairEndsOn(result.hits, 2);
    REQUIRE(ends.size() == 2);
    REQUIRE(ends[0].start == 0);
    REQUIRE(ends[0].end == 0);
    REQUIRE(ends[1].end > ends[1].start);
  }

  SECTION("resuming inside the quote still closes that pair before the fence")
  {
    const std::vector<UnicodeString> lines = {UnicodeString(u"```python"),
                                              UnicodeString(u"x = \"\"\"never closed"),
                                              UnicodeString(u"```"), UnicodeString(u"# heading")};
    auto* file_type = lib.getFileType(UnicodeString("cn_pair"));
    REQUIRE(file_type != nullptr);
    InvalidatingLineSource source(lines);
    CollectHandler handler;
    TextParser parser;
    parser.setFileType(file_type);
    parser.setLineSource(&source);
    parser.setRegionHandler(&handler);
    parser.parse(0, 2, TextParser::TextParseMode::TPM_CACHE_UPDATE);
    handler.hits.clear();
    parser.parse(2, 2, TextParser::TextParseMode::TPM_CACHE_UPDATE);
    const auto ends = pairEndsOn(handler.hits, 2);
    REQUIRE(ends.size() == 2);
    REQUIRE(ends[0].start == 0);
    REQUIRE(ends[0].end == 0);
    REQUIRE(ends[1].end > ends[1].start);
  }

  SECTION("a closed quote keeps its own pair and the fence keeps its own")
  {
    const std::vector<UnicodeString> lines = {UnicodeString(u"```python"), UnicodeString(u"x = \"\"\"ok\"\"\""),
                                              UnicodeString(u"```")};
    const auto result = parseLines(lib, UnicodeString("cn_pair"), lines, TextParser::TextParseMode::TPM_CACHE_OFF);
    const auto quote_ends = pairEndsOn(result.hits, 1);
    REQUIRE(quote_ends.size() == 1);
    REQUIRE(quote_ends[0].end - quote_ends[0].start == 3);
    const auto fence_ends = pairEndsOn(result.hits, 2);
    REQUIRE(fence_ends.size() == 1);
    REQUIRE(fence_ends[0].end > fence_ends[0].start);
  }

  SECTION("an unclosed comment does not take the fence pair")
  {
    const std::vector<UnicodeString> lines = {UnicodeString(u"```c"), UnicodeString(u"int x; /* never closed"),
                                              UnicodeString(u"```")};
    const auto result = parseLines(lib, UnicodeString("cn_pair"), lines, TextParser::TextParseMode::TPM_CACHE_OFF);
    const auto ends = pairEndsOn(result.hits, 2);
    REQUIRE(ends.size() == 2);
    REQUIRE(ends[0].start == 0);
    REQUIRE(ends[0].end == 0);
    REQUIRE(ends[1].end > ends[1].start);
  }

  SECTION("a mid-line quote does not take the enclosing pair")
  {
    const auto hits = parseLine(lib, UnicodeString("cn_pair_line"), UnicodeString(u"<s>\"abc</s>"));
    std::vector<RegionHit> ends;
    for (const auto& hit : hits) {
      if (hit.name.compare(pair_end) == 0) {
        ends.push_back(hit);
      }
    }
    REQUIRE(ends.size() == 2);
    REQUIRE(ends[0].start == ends[0].end);
    REQUIRE(ends[0].start == 7);
    REQUIRE(ends[1].start == 7);
    REQUIRE(ends[1].end > ends[1].start);
  }

  SECTION("a template backtick on another group does not take the fence pair")
  {
    const std::vector<UnicodeString> lines = {UnicodeString(u"```javascript"),
                                              UnicodeString(u"const s = `never closed"),
                                              UnicodeString(u"```")};
    const auto result =
        parseLines(lib, UnicodeString("cn_pair_js"), lines, TextParser::TextParseMode::TPM_CACHE_OFF);
    const auto ends = pairEndsOn(result.hits, 2);
    REQUIRE(ends.size() == 2);
    REQUIRE(ends[0].start == 0);
    REQUIRE(ends[0].end == 0);
    REQUIRE(ends[1].end > ends[1].start);
  }

  SECTION("multiple nested unclosed pairs all close before the fence")
  {
    const std::vector<UnicodeString> lines = {UnicodeString(u"```code"), UnicodeString(u"(\"unclosed"),
                                              UnicodeString(u"```")};
    const auto result =
        parseLines(lib, UnicodeString("cn_pair_multi"), lines, TextParser::TextParseMode::TPM_CACHE_OFF);
    const auto ends = pairEndsOn(result.hits, 2);
    REQUIRE(ends.size() == 3);
    REQUIRE(ends[0].start == 0);
    REQUIRE(ends[0].end == 0);
    REQUIRE(ends[1].start == 0);
    REQUIRE(ends[1].end == 0);
    REQUIRE(ends[2].end > ends[2].start);
  }

  SECTION("named pair regions close on force-close")
  {
    const std::vector<UnicodeString> lines = {UnicodeString(u"```code"), UnicodeString(u"<<unclosed"),
                                              UnicodeString(u"```")};
    const auto result =
        parseLines(lib, UnicodeString("cn_pair_multi"), lines, TextParser::TextParseMode::TPM_CACHE_OFF);
    const auto ends = pairEndsOn(result.hits, 2);
    REQUIRE(ends.size() == 2);
    REQUIRE(ends[0].start == 0);
    REQUIRE(ends[0].end == 0);
    REQUIRE(ends[1].end > ends[1].start);
  }
}
