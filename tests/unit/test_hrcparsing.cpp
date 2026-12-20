#include <catch2/catch_amalgamated.hpp>
#include <system_error>
#include <vector>
#include "colorer/FileType.h"
#include "colorer/HrcLibrary.h"
#include "colorer/LineSource.h"
#include "colorer/ParserFactory.h"
#include "colorer/Region.h"
#include "colorer/RegionHandler.h"
#include "colorer/Scheme.h"
#include "colorer/TextParser.h"
#include "colorer/utils/Environment.h"
#include "colorer/utils/FileSystems.h"
#include "colorer/xml/XmlInputSource.h"

namespace {

XmlInputSource hrcInput(const char* file_name)
{
  auto path = fs::path(__FILE__).parent_path() / "data" / file_name;
  return XmlInputSource(UnicodeString(path.c_str()), nullptr);
}

}  // namespace

TEST_CASE("Load hrc", "[hrc]")
{
  XmlInputSource file1 = hrcInput("type_cue.hrc");
  HrcLibrary lib;
  lib.loadSource(&file1);
}

TEST_CASE("Region spellcheck attribute", "[hrc]")
{
  XmlInputSource file = hrcInput("type_spell.hrc");
  HrcLibrary lib;
  lib.loadSource(&file);

  const auto region = [&](const char* name) {
    UnicodeString full(name);
    const Region* found = lib.getRegion(&full);
    REQUIRE(found != nullptr);
    return found;
  };

  REQUIRE(region("spell:Yes")->getSpellcheck() == Region::Spellcheck::Yes);
  REQUIRE(region("spell:Yes")->getSpellcheckDecision() == Region::Spellcheck::Yes);

  REQUIRE(region("spell:No")->getSpellcheck() == Region::Spellcheck::No);
  REQUIRE(region("spell:No")->getSpellcheckDecision() == Region::Spellcheck::No);

  REQUIRE(region("spell:Plain")->getSpellcheck() == Region::Spellcheck::Inherit);
  REQUIRE(region("spell:Plain")->getSpellcheckDecision() == Region::Spellcheck::Inherit);

  REQUIRE(region("spell:Broken")->getSpellcheck() == Region::Spellcheck::Inherit);
  REQUIRE(region("spell:Broken")->getSpellcheckDecision() == Region::Spellcheck::Inherit);

  REQUIRE(region("spell:YesChild")->getSpellcheck() == Region::Spellcheck::Inherit);
  REQUIRE(region("spell:YesChild")->getSpellcheckDecision() == Region::Spellcheck::Yes);
  REQUIRE(region("spell:YesGrand")->getSpellcheck() == Region::Spellcheck::Inherit);
  REQUIRE(region("spell:YesGrand")->getSpellcheckDecision() == Region::Spellcheck::Yes);

  REQUIRE(region("spell:NoChild")->getSpellcheck() == Region::Spellcheck::Inherit);
  REQUIRE(region("spell:NoChild")->getSpellcheckDecision() == Region::Spellcheck::No);

  REQUIRE(region("spell:PlainChild")->getSpellcheckDecision() == Region::Spellcheck::Inherit);

  REQUIRE(region("spell:OwnYes")->getSpellcheck() == Region::Spellcheck::Yes);
  REQUIRE(region("spell:OwnYes")->getSpellcheckDecision() == Region::Spellcheck::Yes);

  REQUIRE(region("spell:BrokenOnYes")->getSpellcheck() == Region::Spellcheck::Inherit);
  REQUIRE(region("spell:BrokenOnYes")->getSpellcheckDecision() == Region::Spellcheck::Yes);
}

TEST_CASE("Region parent may be defined later in the type", "[hrc]")
{
  XmlInputSource file = hrcInput("type_spell.hrc");
  HrcLibrary lib;
  lib.loadSource(&file);

  const auto region = [&](const char* name) {
    UnicodeString full(name);
    const Region* found = lib.getRegion(&full);
    REQUIRE(found != nullptr);
    return found;
  };

  const auto* root = region("spellfwd:Root");
  const auto* child = region("spellfwd:Child");
  REQUIRE(region("spellfwd:Grand")->getParent() == child);
  REQUIRE(child->getParent() == root);
  REQUIRE(root->getParent() == nullptr);
  REQUIRE(region("spellfwd:EarlyNo")->getParent() == region("spellfwd:LateNo"));
}

TEST_CASE("Region spellcheck follows a parent defined later", "[hrc]")
{
  XmlInputSource file = hrcInput("type_spell.hrc");
  HrcLibrary lib;
  lib.loadSource(&file);

  const auto region = [&](const char* name) {
    UnicodeString full(name);
    const Region* found = lib.getRegion(&full);
    REQUIRE(found != nullptr);
    return found;
  };

  REQUIRE(region("spellfwd:Grand")->getSpellcheck() == Region::Spellcheck::Inherit);
  REQUIRE(region("spellfwd:Grand")->getSpellcheckDecision() == Region::Spellcheck::Yes);
  REQUIRE(region("spellfwd:Child")->getSpellcheck() == Region::Spellcheck::Inherit);
  REQUIRE(region("spellfwd:Child")->getSpellcheckDecision() == Region::Spellcheck::Yes);
  REQUIRE(region("spellfwd:EarlyNo")->getSpellcheck() == Region::Spellcheck::Inherit);
  REQUIRE(region("spellfwd:EarlyNo")->getSpellcheckDecision() == Region::Spellcheck::No);
  REQUIRE(region("spellfwd:EarlyOwn")->getSpellcheck() == Region::Spellcheck::Yes);
  REQUIRE(region("spellfwd:EarlyOwn")->getSpellcheckDecision() == Region::Spellcheck::Yes);
}

TEST_CASE("Region parent that closes a cycle is dropped", "[hrc]")
{
  XmlInputSource file = hrcInput("type_spell.hrc");
  HrcLibrary lib;
  lib.loadSource(&file);

  const auto region = [&](const char* name) {
    UnicodeString full(name);
    const Region* found = lib.getRegion(&full);
    REQUIRE(found != nullptr);
    return found;
  };

  REQUIRE(region("spellcyc:Self")->getParent() == nullptr);
  REQUIRE(region("spellcyc:Self")->getSpellcheckDecision() == Region::Spellcheck::No);

  const auto* a = region("spellcyc:A");
  const auto* b = region("spellcyc:B");
  REQUIRE(b->getParent() == a);
  REQUIRE(a->getParent() == nullptr);
  REQUIRE_FALSE(a->hasParent(b));
  REQUIRE(b->hasParent(a));
  REQUIRE(a->getSpellcheckDecision() == Region::Spellcheck::Inherit);
  REQUIRE(b->getSpellcheckDecision() == Region::Spellcheck::Yes);
}

TEST_CASE("Type spellcheck-text attribute", "[hrc]")
{
  XmlInputSource file = hrcInput("type_spell.hrc");
  HrcLibrary lib;
  lib.loadSource(&file);

  const auto type = [&](const char* name) {
    auto* found = lib.getFileType(UnicodeString(name));
    REQUIRE(found != nullptr);
    return found;
  };

  const auto* spell = type("spell");
  REQUIRE(spell->getSpellcheckText());
  REQUIRE(spell->getParamCount() == 1);
  REQUIRE(spell->enumParams().front() == UnicodeString("flag"));
  REQUIRE(spell->getParamValue(UnicodeString("spellcheck-text")) == nullptr);

  REQUIRE_FALSE(type("spellplain")->getSpellcheckText());
  REQUIRE(type("spellplain")->getParamCount() == 0);

  REQUIRE_FALSE(type("spellbad")->getSpellcheckText());
  REQUIRE(type("spellbad")->getParamValue(UnicodeString("spellcheck-text")) == nullptr);
}

TEST_CASE("Late type load still builds search nodes", "[hrc]")
{
  XmlInputSource index = hrcInput("late_index.hrc");
  HrcLibrary lib;
  lib.loadProtoTypes(&index);

  auto* type_a = lib.getFileType(UnicodeString("latea"));
  REQUIRE(type_a != nullptr);
  lib.loadFileType(type_a);

  auto* type_c = lib.getFileType(UnicodeString("latec"));
  REQUIRE(type_c != nullptr);
  REQUIRE(type_c->getBaseScheme() != nullptr);

  UnicodeString child_name("lateb:Child");
  UnicodeString parent_name("latec:P");
  const Region* child = lib.getRegion(&child_name);
  const Region* parent = lib.getRegion(&parent_name);
  REQUIRE(child != nullptr);
  REQUIRE(parent != nullptr);
  REQUIRE(child->getParent() == parent);
  REQUIRE(child->getSpellcheckDecision() == Region::Spellcheck::Yes);

  class OneLine : public LineSource
  {
   public:
    explicit OneLine(UnicodeString line) : line_(std::move(line)) {}
    UnicodeString* getLine(size_t lno) override { return lno == 0 ? &line_ : nullptr; }

   private:
    UnicodeString line_;
  };

  class Hits : public RegionHandler
  {
   public:
    std::vector<UnicodeString> names;
    void addRegion(size_t /*lno*/, UnicodeString* /*line*/, int /*sx*/, int /*ex*/, const Region* region) override
    {
      names.push_back(region->getName());
    }
    void enterScheme(size_t /*lno*/, UnicodeString* /*line*/, int /*sx*/, int /*ex*/, const Region* /*region*/,
                     const Scheme* /*scheme*/) override
    {
    }
    void leaveScheme(size_t /*lno*/, UnicodeString* /*line*/, int /*sx*/, int /*ex*/, const Region* /*region*/,
                     const Scheme* /*scheme*/) override
    {
    }
  };

  OneLine source(UnicodeString("lateword"));
  Hits hits;
  TextParser parser;
  parser.setFileType(type_c);
  parser.setLineSource(&source);
  parser.setRegionHandler(&hits);
  parser.parse(0, 1, TextParser::TextParseMode::TPM_CACHE_OFF);

  bool saw_word = false;
  for (const auto& name : hits.names) {
    if (name == UnicodeString("latec:Word")) {
      saw_word = true;
    }
  }
  REQUIRE(saw_word);
}

TEST_CASE("Rejected duplicate private package still links a later type load", "[hrc]")
{
  XmlInputSource index = hrcInput("pkg_index.hrc");
  HrcLibrary lib;
  lib.loadProtoTypes(&index);

  auto* type_a = lib.getFileType(UnicodeString("pkga"));
  REQUIRE(type_a != nullptr);
  lib.loadFileType(type_a);
  REQUIRE(type_a->getBaseScheme() != nullptr);

  UnicodeString pkg_tok("pkg:Tok");
  REQUIRE(lib.getRegion(&pkg_tok) != nullptr);

  auto* type_b = lib.getFileType(UnicodeString("pkgb"));
  REQUIRE(type_b != nullptr);
  lib.loadFileType(type_b);
  REQUIRE(type_b->getBaseScheme() == nullptr);
  REQUIRE(lib.getFileType(UnicodeString("pkg")) != nullptr);
  REQUIRE(lib.getRegion(&pkg_tok) != nullptr);

  auto* type_c = lib.getFileType(UnicodeString("pkgc"));
  REQUIRE(type_c != nullptr);
  lib.loadFileType(type_c);
  REQUIRE(type_c->getBaseScheme() != nullptr);

  UnicodeString child_name("pkgc:Child");
  UnicodeString root_name("pkgc:Root");
  const Region* child = lib.getRegion(&child_name);
  const Region* root = lib.getRegion(&root_name);
  REQUIRE(child != nullptr);
  REQUIRE(root != nullptr);
  REQUIRE(child->getParent() == root);
  REQUIRE(child->getSpellcheckDecision() == Region::Spellcheck::Yes);

  class OneLine : public LineSource
  {
   public:
    explicit OneLine(UnicodeString line) : line_(std::move(line)) {}
    UnicodeString* getLine(size_t lno) override { return lno == 0 ? &line_ : nullptr; }

   private:
    UnicodeString line_;
  };

  class Hits : public RegionHandler
  {
   public:
    std::vector<UnicodeString> names;
    void addRegion(size_t /*lno*/, UnicodeString* /*line*/, int /*sx*/, int /*ex*/, const Region* region) override
    {
      names.push_back(region->getName());
    }
    void enterScheme(size_t /*lno*/, UnicodeString* /*line*/, int /*sx*/, int /*ex*/, const Region* /*region*/,
                     const Scheme* /*scheme*/) override
    {
    }
    void leaveScheme(size_t /*lno*/, UnicodeString* /*line*/, int /*sx*/, int /*ex*/, const Region* /*region*/,
                     const Scheme* /*scheme*/) override
    {
    }
  };

  OneLine source(UnicodeString("pkgcword"));
  Hits hits;
  TextParser parser;
  parser.setFileType(type_c);
  parser.setLineSource(&source);
  parser.setRegionHandler(&hits);
  parser.parse(0, 1, TextParser::TextParseMode::TPM_CACHE_OFF);

  bool saw_word = false;
  for (const auto& name : hits.names) {
    if (name == UnicodeString("pkgc:Word")) {
      saw_word = true;
    }
  }
  REQUIRE(saw_word);
}

TEST_CASE("Partially failed nested load still links a retained forward parent", "[hrc]")
{
  XmlInputSource index = hrcInput("failp_index.hrc");
  HrcLibrary lib;
  lib.loadProtoTypes(&index);

  auto* type_pkg = lib.getFileType(UnicodeString("failpkgload"));
  REQUIRE(type_pkg != nullptr);
  lib.loadFileType(type_pkg);
  REQUIRE(type_pkg->getBaseScheme() != nullptr);
  REQUIRE(lib.getFileType(UnicodeString("failpkg")) != nullptr);

  auto* type_a = lib.getFileType(UnicodeString("faila"));
  REQUIRE(type_a != nullptr);
  lib.loadFileType(type_a);
  REQUIRE(type_a->getBaseScheme() != nullptr);

  auto* type_b = lib.getFileType(UnicodeString("failb"));
  REQUIRE(type_b != nullptr);
  REQUIRE(type_b->getBaseScheme() != nullptr);

  UnicodeString child_name("failb:Child");
  UnicodeString root_name("failb:Root");
  const Region* child = lib.getRegion(&child_name);
  const Region* root = lib.getRegion(&root_name);
  REQUIRE(child != nullptr);
  REQUIRE(root != nullptr);
  REQUIRE(child->getParent() == root);
  REQUIRE(child->getSpellcheckDecision() == Region::Spellcheck::Yes);
}

TEST_CASE("Load HRC expands a SYSTEM entity into the type tree", "[hrc]")
{
  XmlInputSource file = hrcInput("type_entity_incl.hrc");
  HrcLibrary lib;
  lib.loadSource(&file);
  auto* type = lib.getFileType(UnicodeString("entinc"));
  REQUIRE(type != nullptr);
  REQUIRE(type->getBaseScheme() != nullptr);
  REQUIRE(*type->getBaseScheme()->getName() == UnicodeString("entinc:entinc"));
}

TEST_CASE("Duplicate prototype replaces the FileType shell before type load", "[hrc]")
{
  XmlInputSource base = hrcInput("ov_base.hrc");
  XmlInputSource repl = hrcInput("ov_replace.hrc");
  HrcLibrary lib;
  lib.loadProtoTypes(&base);
  lib.loadProtoTypes(&repl);

  auto* type = lib.getFileType(UnicodeString("ov"));
  REQUIRE(type != nullptr);
  REQUIRE(type->getDescription() == UnicodeString("overlay replace"));
  REQUIRE(*type->getParamValue(UnicodeString("flag")) == UnicodeString("replace"));

  UnicodeString repl_name(".repl");
  REQUIRE(lib.chooseFileType(&repl_name, nullptr) == type);

  lib.loadFileType(type);
  REQUIRE(type->getBaseScheme() != nullptr);
}

TEST_CASE("hrcsettings updates a prototype before type load", "[hrc]")
{
  XmlInputSource base = hrcInput("ov_base.hrc");
  XmlInputSource settings = hrcInput("ov_settings.xml");
  HrcLibrary lib;
  lib.loadProtoTypes(&base);
  lib.loadHrcSettings(settings);

  auto* type = lib.getFileType(UnicodeString("ov"));
  REQUIRE(type != nullptr);
  REQUIRE(*type->getParamValue(UnicodeString("flag")) == UnicodeString("settings"));

  UnicodeString set_name(".set");
  REQUIRE(lib.chooseFileType(&set_name, nullptr) == type);
}

TEST_CASE("Duplicate prototype after type load is an error", "[hrc]")
{
  XmlInputSource base = hrcInput("ov_base.hrc");
  XmlInputSource repl = hrcInput("ov_replace.hrc");
  HrcLibrary lib;
  lib.loadProtoTypes(&base);
  auto* type = lib.getFileType(UnicodeString("ov"));
  lib.loadFileType(type);

  REQUIRE_THROWS_AS(lib.loadProtoTypes(&repl), HrcLibraryException);
  REQUIRE_THROWS_WITH(lib.loadProtoTypes(&repl),
                      Catch::Matchers::ContainsSubstring("before type content is loaded"));

  auto* still = lib.getFileType(UnicodeString("ov"));
  REQUIRE(still == type);
  REQUIRE(still->getDescription() == UnicodeString("overlay base"));
}

TEST_CASE("hrcsettings after type load is an error", "[hrc]")
{
  XmlInputSource base = hrcInput("ov_base.hrc");
  XmlInputSource settings = hrcInput("ov_settings.xml");
  HrcLibrary lib;
  lib.loadProtoTypes(&base);
  lib.loadFileType(lib.getFileType(UnicodeString("ov")));

  REQUIRE_THROWS_AS(lib.loadHrcSettings(settings), HrcLibraryException);
  REQUIRE_THROWS_WITH(lib.loadHrcSettings(settings),
                      Catch::Matchers::ContainsSubstring("before type content is loaded"));
  REQUIRE(*lib.getFileType(UnicodeString("ov"))->getParamValue(UnicodeString("flag")) == UnicodeString("base"));
}

TEST_CASE("Prototype overlay of a new name is refused after another type is loaded", "[hrc]")
{
  XmlInputSource base = hrcInput("ov_base.hrc");
  XmlInputSource cue = hrcInput("type_cue.hrc");
  HrcLibrary lib;
  lib.loadProtoTypes(&base);
  lib.loadFileType(lib.getFileType(UnicodeString("ov")));

  REQUIRE_THROWS_AS(lib.loadProtoTypes(&cue), HrcLibraryException);
  REQUIRE(lib.getFileType(UnicodeString("cue")) == nullptr);
}

TEST_CASE("ParserFactory loadHrcPath after type load logs and returns", "[hrc]")
{
  ParserFactory factory;
  auto base_path = fs::path(__FILE__).parent_path() / "data" / "ov_base.hrc";
  UnicodeString base_location(base_path.c_str());
  factory.loadHrcPath(&base_location);
  factory.getHrcLibrary().loadFileType(factory.getHrcLibrary().getFileType(UnicodeString("ov")));

  auto cue_path = fs::path(__FILE__).parent_path() / "data" / "type_cue.hrc";
  UnicodeString cue_location(cue_path.c_str());
  REQUIRE_NOTHROW(factory.loadHrcPath(&cue_location));
  REQUIRE(factory.getHrcLibrary().getFileType(UnicodeString("cue")) == nullptr);

  auto settings_path = fs::path(__FILE__).parent_path() / "data" / "ov_settings.xml";
  UnicodeString settings_location(settings_path.c_str());
  REQUIRE_THROWS_AS(factory.loadHrcSettings(&settings_location, true), HrcLibraryException);
}

TEST_CASE("Full load then duplicate prototype is an error", "[hrc]")
{
  XmlInputSource base = hrcInput("ov_base.hrc");
  XmlInputSource repl = hrcInput("ov_replace.hrc");
  HrcLibrary lib;
  lib.loadSource(&base);

  REQUIRE_THROWS_AS(lib.loadSource(&repl), HrcLibraryException);
  REQUIRE_THROWS_WITH(lib.loadSource(&repl),
                      Catch::Matchers::ContainsSubstring("type content is already loaded"));

  auto* type = lib.getFileType(UnicodeString("ov"));
  REQUIRE(type != nullptr);
  REQUIRE(type->getDescription() == UnicodeString("overlay base"));
  REQUIRE(type->getBaseScheme() != nullptr);
}

TEST_CASE("HRC SYSTEM entity loads from a path with spaces and Cyrillic", "[hrc]")
{
  const auto root = fs::temp_directory_path() / fs::u8path("colorer_hrc_русс еще с");
  fs::remove_all(root);
  fs::create_directories(root);
  struct RemoveAll {
    fs::path p;
    ~RemoveAll()
    {
      std::error_code ec;
      fs::remove_all(p, ec);
    }
  } cleanup {root};

  const auto data = fs::path(__FILE__).parent_path() / "data";
  fs::copy_file(data / "type_entity_incl.hrc", root / "type_entity_incl.hrc");
  fs::copy_file(data / "type_entity_frag.hrc", root / "type_entity_frag.hrc");

  XmlInputSource file(colorer::Environment::from_filepath(root / "type_entity_incl.hrc"), nullptr);
  HrcLibrary lib;
  REQUIRE_NOTHROW(lib.loadSource(&file));
  auto* type = lib.getFileType(UnicodeString("entinc"));
  REQUIRE(type != nullptr);
  REQUIRE(type->getBaseScheme() != nullptr);
  REQUIRE(*type->getBaseScheme()->getName() == UnicodeString("entinc:entinc"));
}
