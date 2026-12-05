#include "base/json_schema.h"

#include <gtest/gtest.h>

using namespace wb;

namespace {

const json kSchema = json::parse(R"({
  "type": "object",
  "properties": {
    "path": {"type": "string", "minLength": 1},
    "mode": {"type": "string", "enum": ["read", "write"]},
    "count": {"type": "integer", "minimum": 1, "maximum": 10},
    "tags": {"type": "array", "items": {"type": "string"}, "maxItems": 2},
    "opt": {"type": ["string", "null"]}
  },
  "required": ["path"],
  "additionalProperties": false
})");

}  // namespace

TEST(JsonSchema, AcceptsAValidObject) {
    EXPECT_TRUE(validate_json(kSchema, json{{"path", "a"}, {"mode", "read"}, {"count", 3}, {"tags", {"x"}}, {"opt", nullptr}}).empty());
    EXPECT_TRUE(validate_json(kSchema, json{{"path", "a"}, {"count", 2.0}}).empty());  // integral float is an integer
}

TEST(JsonSchema, ReportsEachViolation) {
    const auto e = validate_json(kSchema, json{{"mode", "x"}, {"count", 11}, {"tags", {"a", "b", "c"}}, {"extra", 1}});
    EXPECT_GE(e.size(), 5U);
    const auto joined = [&] {
        std::string s;
        for (const auto& m : e) s += m + "\n";
        return s;
    }();
    EXPECT_NE(joined.find("missing required property 'path'"), std::string::npos) << joined;
    EXPECT_NE(joined.find("$.mode"), std::string::npos) << joined;
    EXPECT_NE(joined.find("$.count"), std::string::npos) << joined;
    EXPECT_NE(joined.find("$.tags"), std::string::npos) << joined;
    EXPECT_NE(joined.find("unexpected property 'extra'"), std::string::npos) << joined;
}

TEST(JsonSchema, TypeMismatchesAndNesting) {
    EXPECT_FALSE(validate_json(kSchema, json{{"path", 5}}).empty());
    EXPECT_FALSE(validate_json(kSchema, json{{"path", "a"}, {"count", 1.5}}).empty());
    EXPECT_FALSE(validate_json(kSchema, json{{"path", "a"}, {"tags", {1}}}).empty());
    EXPECT_FALSE(validate_json(kSchema, json::array()).empty());
    EXPECT_FALSE(validate_json(kSchema, json{{"path", ""}}).empty());
}

TEST(JsonSchema, ErrorCountIsCapped) {
    json schema = {{"type", "array"}, {"items", {{"type", "string"}}}};
    json value = json::array();
    for (int i = 0; i < 50; ++i) value.push_back(i);
    EXPECT_EQ(validate_json(schema, value, 5).size(), 5U);
}

TEST(JsonSchema, AnyOfOneOfAndConst) {
    const json schema = {{"anyOf", {json{{"type", "string"}}, json{{"type", "integer"}}}}};
    EXPECT_TRUE(validate_json(schema, "x").empty());
    EXPECT_TRUE(validate_json(schema, 3).empty());
    EXPECT_FALSE(validate_json(schema, true).empty());
    EXPECT_TRUE(validate_json(json{{"const", 7}}, 7).empty());
    EXPECT_FALSE(validate_json(json{{"const", 7}}, 8).empty());
}

TEST(JsonSchema, DeepSchemasDoNotRecurseForever) {
    json schema = {{"type", "object"}};
    json* cur = &schema;
    json value = json::object();
    json* vcur = &value;
    for (int i = 0; i < 200; ++i) {
        (*cur)["properties"] = {{"x", {{"type", "object"}}}};
        cur = &(*cur)["properties"]["x"];
        (*vcur)["x"] = json::object();
        vcur = &(*vcur)["x"];
    }
    EXPECT_TRUE(validate_json(schema, value).empty());
}

TEST(Json, IntegersOutOfRangeFallBack) {
    // Untrusted numbers: a double beyond long long has no conversion (undefined behaviour), so the fallback is used.
    const json j = *parse_json(R"({"a": 42, "b": 7.9, "c": 3.3e72, "d": -1e300, "e": 18446744073709551615, "f": "9"})");
    EXPECT_EQ(jint(j, "a", -1), 42);
    EXPECT_EQ(jint(j, "b", -1), 7);
    EXPECT_EQ(jint(j, "c", -1), -1);
    EXPECT_EQ(jint(j, "d", -1), -1);
    EXPECT_EQ(jint(j, "e", -1), -1);
    EXPECT_EQ(jint(j, "f", -1), -1);
    EXPECT_FALSE(json_int(j["c"]));
}

TEST(Json, NumbersAreReadAsDoubles) {
    const json j = *parse_json(R"({"a": 1.5, "b": 2, "c": "3", "d": null, "e": true})");
    EXPECT_DOUBLE_EQ(jnum(j, "a"), 1.5);
    EXPECT_DOUBLE_EQ(jnum(j, "b"), 2.0);
    EXPECT_DOUBLE_EQ(jnum(j, "c", -1), -1);  // a string is no number
    EXPECT_DOUBLE_EQ(jnum(j, "d", -1), -1);
    EXPECT_DOUBLE_EQ(jnum(j, "e", -1), -1);
    EXPECT_DOUBLE_EQ(jnum(j, "missing", -1), -1);
    EXPECT_DOUBLE_EQ(jnum(json::array({1}), "a", -1), -1);  // not an object
}

TEST(Json, ArraysAreFoundOnlyWhenTheyAreArrays) {
    const json j = *parse_json(R"({"a": [1, 2], "o": {"x": 1}, "s": "[]", "n": null})");
    ASSERT_NE(jarr(j, "a"), nullptr);
    EXPECT_EQ(jarr(j, "a")->size(), 2u);
    EXPECT_EQ(jarr(j, "o"), nullptr);
    EXPECT_EQ(jarr(j, "s"), nullptr);
    EXPECT_EQ(jarr(j, "n"), nullptr);
    EXPECT_EQ(jarr(j, "missing"), nullptr);
    EXPECT_EQ(jarr(json("text"), "a"), nullptr);
}

TEST(Json, StringListsKeepTheStringsInOrder) {
    const json j = *parse_json(R"({"a": ["x", 1, " y ", null, "", ["z"], "w"], "o": {"k": "v"}, "s": "x"})");
    EXPECT_EQ(json_strings(j["a"]), (std::vector<std::string>{"x", " y ", "", "w"}));
    EXPECT_TRUE(json_strings(j["o"]).empty());  // an object's values are not a list
    EXPECT_TRUE(json_strings(j["s"]).empty());
    EXPECT_EQ(jstrings(j, "a"), (std::vector<std::string>{"x", " y ", "", "w"}));
    EXPECT_TRUE(jstrings(j, "o").empty());
    EXPECT_TRUE(jstrings(j, "s").empty());
    EXPECT_TRUE(jstrings(j, "missing").empty());
    EXPECT_TRUE(jstrings(json::array({"x"}), "a").empty());  // not an object
}

TEST(Json, TrimmedStringListsDropBlankEntries) {
    const json j = *parse_json(R"({"a": ["x", "  ", 1, " y\t", "", "\n z \n"], "o": {"k": "v"}})");
    EXPECT_EQ(jstrings_trimmed(j, "a"), (std::vector<std::string>{"x", "y", "z"}));
    EXPECT_EQ(json_strings_trimmed(j["a"]), (std::vector<std::string>{"x", "y", "z"}));
    EXPECT_TRUE(jstrings_trimmed(j, "o").empty());
    EXPECT_TRUE(jstrings_trimmed(j, "missing").empty());
    EXPECT_TRUE(json_strings_trimmed(json("x")).empty());
}
