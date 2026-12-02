// Minimal, order-preserving edits of one property inside "properties":{...} of a PowerToys
// module settings.json. Everything else in the file (unknown keys, formatting) is left byte-for-byte,
// so YDesk can own the options without a JSON library and without rewriting the original file.
#pragma once
#include <string>

namespace ydesk {
// Index just past the JSON value starting at `at` (string, number, literal, object or array); npos on error.
inline size_t JsonValueEnd(std::string const& s, size_t at) {
    if (at >= s.size()) return std::string::npos;
    char c = s[at];
    if (c == '"') {
        for (size_t i = at + 1; i < s.size(); ++i) { if (s[i] == '\\') ++i; else if (s[i] == '"') return i + 1; }
        return std::string::npos;
    }
    if (c == '{' || c == '[') {
        int depth = 0;
        for (size_t i = at; i < s.size(); ++i) {
            if (s[i] == '"') { i = JsonValueEnd(s, i); if (i == std::string::npos) return i; --i; continue; }
            if (s[i] == '{' || s[i] == '[') ++depth;
            else if (s[i] == '}' || s[i] == ']') { if (--depth == 0) return i + 1; }
        }
        return std::string::npos;
    }
    size_t i = at;
    while (i < s.size() && s[i] != ',' && s[i] != '}' && s[i] != ']' && s[i] != ' ' && s[i] != '\n' && s[i] != '\r' && s[i] != '\t') ++i;
    return i;
}
// Finds `"key":` at depth 1 of the object that starts at `objectStart` ('{'). Returns value start or npos.
inline size_t JsonFindKey(std::string const& s, size_t objectStart, std::string const& key, size_t* objectEnd = nullptr) {
    size_t end = JsonValueEnd(s, objectStart);
    if (end == std::string::npos) return end;
    if (objectEnd) *objectEnd = end;
    size_t i = objectStart + 1;
    while (i < end) {
        while (i < end && (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t' || s[i] == ',')) ++i;
        if (i >= end || s[i] == '}') break;
        if (s[i] != '"') return std::string::npos;
        size_t keyEnd = JsonValueEnd(s, i);
        if (keyEnd == std::string::npos) return keyEnd;
        auto name = s.substr(i + 1, keyEnd - i - 2);
        i = keyEnd;
        while (i < end && (s[i] == ' ' || s[i] == ':' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t')) ++i;
        if (name == key) return i;
        i = JsonValueEnd(s, i);
        if (i == std::string::npos) return i;
    }
    return std::string::npos;
}
inline bool JsonReadProperty(std::string const& json, std::string const& key, std::string& raw) {
    size_t props = JsonFindKey(json, json.find('{'), "properties");
    if (props == std::string::npos || json[props] != '{') return false;
    size_t at = JsonFindKey(json, props, key);
    if (at == std::string::npos) return false;
    size_t end = JsonValueEnd(json, at);
    if (end == std::string::npos) return false;
    raw = json.substr(at, end - at);
    return true;
}
inline bool JsonReadRootProperty(std::string const& json, std::string const& key, std::string& raw) {
    size_t root = json.find('{');
    if (root == std::string::npos) return false;
    size_t at = JsonFindKey(json, root, key);
    if (at == std::string::npos) return false;
    size_t end = JsonValueEnd(json, at);
    if (end == std::string::npos) return false;
    raw = json.substr(at, end - at);
    return true;
}
// Sets top-level <key> on the root JSON object to `rawValue` (already valid JSON text). Adds the key if missing.
inline bool JsonPatchRootProperty(std::string& json, std::string const& key, std::string const& rawValue) {
    size_t root = json.find('{');
    if (root == std::string::npos) return false;
    size_t rootEnd = 0;
    size_t at = JsonFindKey(json, root, key, &rootEnd);
    if (at != std::string::npos) {
        size_t end = JsonValueEnd(json, at);
        if (end == std::string::npos) return false;
        json.replace(at, end - at, rawValue);
        return true;
    }
    if (rootEnd == std::string::npos || rootEnd < root + 2) return false;
    size_t close = rootEnd - 1;
    size_t before = close;
    while (before > root + 1 && (json[before - 1] == ' ' || json[before - 1] == '\n' || json[before - 1] == '\r' || json[before - 1] == '\t')) --before;
    bool empty = before == root + 1;
    json.insert(before, std::string(empty ? "" : ",") + "\"" + key + "\":" + rawValue);
    return true;
}
// Sets properties.<key> to `rawValue` (already valid JSON text). Adds the key if it is missing.
inline bool JsonPatchProperty(std::string& json, std::string const& key, std::string const& rawValue) {
    size_t root = json.find('{');
    if (root == std::string::npos) return false;
    size_t props = JsonFindKey(json, root, "properties");
    if (props == std::string::npos || json[props] != '{') return false;
    size_t propsEnd = 0;
    size_t at = JsonFindKey(json, props, key, &propsEnd);
    if (at != std::string::npos) {
        size_t end = JsonValueEnd(json, at);
        if (end == std::string::npos) return false;
        json.replace(at, end - at, rawValue);
        return true;
    }
    size_t close = propsEnd - 1;  // the '}' of properties
    size_t before = close;
    while (before > props + 1 && (json[before - 1] == ' ' || json[before - 1] == '\n' || json[before - 1] == '\r' || json[before - 1] == '\t')) --before;
    bool empty = before == props + 1;
    json.insert(before, std::string(empty ? "" : ",") + "\"" + key + "\":" + rawValue);
    return true;
}
} // namespace ydesk
