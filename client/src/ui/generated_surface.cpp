#include "ui/generated_surface.h"

#include <map>
#include "ui/markdown.h"
#include "ui/text16.h"

namespace wb::ui {
namespace { constexpr size_t kMaxBytes = 65536; }

std::vector<GeneratedSurfaceBlock> discover_generated_surfaces(std::string_view markdown) {
    std::vector<GeneratedSurfaceBlock> out;
    if (markdown.size() > 1024 * 1024) return out;
    unsigned candidates = 0;
    size_t cursor = 0;
    while (cursor < markdown.size()) {
        const size_t begin = cursor;
        size_t endline = markdown.find('\n', cursor);
        if (endline == std::string_view::npos) endline = markdown.size();
        auto line = markdown.substr(cursor, endline - cursor);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        cursor = endline < markdown.size() ? endline + 1 : endline;
        if (line.empty() || (line[0] != '`' && line[0] != '~')) continue;
        const char marker = line[0];
        size_t n = 0;
        while (n < line.size() && line[n] == marker) ++n;
        if (n < 3 || line.substr(n) != "skowork-ui") continue;
        if (++candidates > 16) return {};
        const size_t body_start = cursor;
        while (cursor < markdown.size()) {
            const size_t close_start = cursor;
            size_t close_end = markdown.find('\n', cursor);
            if (close_end == std::string_view::npos) close_end = markdown.size();
            auto close = markdown.substr(cursor, close_end - cursor);
            if (!close.empty() && close.back() == '\r') close.remove_suffix(1);
            cursor = close_end < markdown.size() ? close_end + 1 : close_end;
            size_t count = 0;
            while (count < close.size() && close[count] == marker) ++count;
            if (count < n || close.substr(count).find_first_not_of(" \t") != std::string_view::npos) continue;
            auto body = markdown.substr(body_start, close_start - body_start);
            if (body.size() > kMaxBytes) break;
            auto surface = parse_generated_surface(body);
            if (!surface) break;
            // Confirm the candidate is actually a top-level code block in the full Markdown context. The raw
            // closing-fence check above is essential: Markdown itself accepts a fence left open at end of input.
            auto blocks = parse_markdown(markdown.substr(0, cursor));
            if (!blocks.empty()) {
                const auto& block = blocks.back();
                while (!body.empty() && (body.back() == '\n' || body.back() == '\r')) body.remove_suffix(1);
                std::string normalized;
                normalized.reserve(body.size());
                for (size_t i = 0; i < body.size(); ++i) {
                    if (body[i] == '\r' && i + 1 < body.size() && body[i + 1] == '\n') continue;
                    normalized.push_back(body[i]);
                }
                if (block.kind == BlockKind::code && block.quote == 0 && block.indent == 0 &&
                    block.language == u"skowork-ui" && block.text == to_utf16(normalized))
                    out.push_back({begin, cursor, std::move(*surface)});
            }
            break;
        }
    }
    return out;
}

namespace {
// The words a surface shows, for the search index: every string except identifiers, types, routes and states.
void shown_words(const json& value, const std::string& key, std::string& out) {
    if (value.is_string()) {
        if (key == "type" || key == "id" || key == "template" || key == "link" || key == "tone" || key == "state" || key == "citations")
            return;
        out += value.get_ref<const std::string&>();
        out += '\n';
    } else if (value.is_object()) {
        for (auto it = value.begin(); it != value.end(); ++it) shown_words(*it, it.key(), out);
    } else if (value.is_array()) {
        for (const auto& v : value) shown_words(v, key, out);
    }
}

std::string text_of(std::string_view markdown, bool all_words) {
    if (markdown.find("skowork-ui") == std::string_view::npos) return std::string(markdown);
    const auto blocks = discover_generated_surfaces(markdown);
    const auto next_line = [&](size_t from) {
        const size_t e = markdown.find('\n', from);
        return e == std::string_view::npos ? markdown.size() : e + 1;
    };
    std::string out;
    size_t cursor = 0, next = 0;
    while (cursor < markdown.size()) {
        if (next < blocks.size() && blocks[next].begin == cursor) {
            if (all_words) shown_words(blocks[next].surface, {}, out);
            else out += jstr(blocks[next].surface, "summary") + "\n";
            cursor = blocks[next++].end;
            continue;
        }
        const size_t endline = next_line(cursor);
        const auto line = markdown.substr(cursor, endline - cursor);
        cursor = endline;
        auto bare = line;
        while (!bare.empty() && (bare.back() == '\n' || bare.back() == '\r' || bare.back() == ' ' || bare.back() == '\t'))
            bare.remove_suffix(1);
        size_t n = 0;
        if (!bare.empty() && (bare[0] == '`' || bare[0] == '~'))
            while (n < bare.size() && bare[n] == bare[0]) ++n;
        if (n < 3 || bare.substr(n) != "skowork-ui") {
            out += line;
            continue;
        }
        // An invalid or incomplete surface: left out up to its closing fence or the end of the message.
        const char marker = bare[0];
        while (cursor < markdown.size()) {
            const size_t close_end = next_line(cursor);
            const auto close = markdown.substr(cursor, close_end - cursor);
            cursor = close_end;
            size_t count = 0;
            while (count < close.size() && close[count] == marker) ++count;
            if (count >= n && close.substr(count).find_first_not_of(" \t\r\n") == std::string_view::npos) break;
        }
    }
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' ')) out.pop_back();
    return out;
}
}  // namespace

std::string generated_surface_text(std::string_view markdown) { return text_of(markdown, false); }
std::string generated_surface_search_text(std::string_view markdown) { return text_of(markdown, true); }

namespace {
std::string str(const json& j, const char* key) {
    return j.is_object() && j.contains(key) && j[key].is_string() ? j[key].get<std::string>() : std::string();
}
std::string scalar(const json& v) {
    if (v.is_string()) return v.get<std::string>();
    if (v.is_number() || v.is_boolean()) return v.dump();
    if (v.is_object()) return str(v, "text");
    return {};
}
std::string one_line(std::string s) {
    for (char& c : s)
        if (c == '\n' || c == '\r') c = ' ';
    return s;
}

// One component as Markdown, whatever fields it has (fix-surface-fallback): what a person would read off the surface.
void readable_component(const json& c, std::string& out) {
    if (!c.is_object()) return;
    if (const auto label = str(c, "label"); !label.empty()) out += "**" + one_line(label) + "**\n\n";
    if (const auto content = str(c, "content"); !content.empty()) out += content + "\n\n";
    if (c.contains("items") && c["items"].is_array()) {
        for (const auto& it : c["items"]) {
            if (!it.is_object()) continue;
            std::string line;
            if (const auto time = str(it, "time"); !time.empty()) line += time + " ";
            std::string title = str(it, "title");
            if (title.empty() && !str(it, "label").empty()) title = str(it, "label") + ": " + scalar(it.value("value", json()));
            const auto link = str(it, "link");
            line += link.starts_with("#/") ? "[" + one_line(title) + "](" + link + ")" : one_line(title);
            for (const char* k : {"due", "owner", "tag", "detail"})
                if (const auto v = str(it, k); !v.empty()) line += " \u00b7 " + one_line(v);
            out += "- " + line + "\n";
        }
        out += "\n";
    }
    if (c.contains("columns") && c["columns"].is_array() && c.contains("rows") && c["rows"].is_array()) {
        std::string head = "|", rule = "|";
        for (const auto& col : c["columns"]) head += " " + one_line(scalar(col)) + " |", rule += "---|";
        out += head + "\n" + rule + "\n";
        for (const auto& row : c["rows"]) {
            if (!row.is_array()) continue;
            std::string line = "|";
            for (const auto& cell : row) line += " " + one_line(scalar(cell)) + " |";
            out += line + "\n";
        }
        out += "\n";
    }
    if (c.contains("points") && c["points"].is_array()) {
        const auto unit = str(c, "unit");
        for (const auto& p : c["points"]) out += "- " + one_line(str(p, "label")) + ": " + scalar(p.value("value", json())) + (unit.empty() ? "" : " " + unit) + "\n";
        out += "\n";
    }
    if (c.contains("edges") && c["edges"].is_array() && c.contains("nodes") && c["nodes"].is_array()) {
        std::map<std::string, std::string> names;
        for (const auto& n : c["nodes"]) names[str(n, "id")] = str(n, "label");
        for (const auto& e : c["edges"]) out += "- " + one_line(names[str(e, "from")]) + " \u2192 " + one_line(names[str(e, "to")]) + "\n";
        out += "\n";
    }
    if (c.contains("options") && c["options"].is_array()) {
        for (const auto& o : c["options"]) out += "- " + one_line(scalar(o)) + "\n";
        out += "\n";
    }
    if (const auto body = str(c, "body"); !body.empty()) {
        std::string meta;
        if (const auto subject = str(c, "subject"); !subject.empty()) meta = subject;
        if (!meta.empty()) out += "> **" + one_line(meta) + "**\n>\n";
        size_t start = 0;
        while (start <= body.size()) {
            const size_t end = body.find('\n', start);
            out += "> " + body.substr(start, end == std::string::npos ? std::string::npos : end - start) + "\n";
            if (end == std::string::npos) break;
            start = end + 1;
        }
        out += "\n";
    }
    if (c.contains("components") && c["components"].is_array())
        for (const auto& child : c["components"]) readable_component(child, out);
}
}  // namespace

std::string generated_surface_readable(std::string_view markdown) {
    if (markdown.find("skowork-ui") == std::string_view::npos) return std::string(markdown);
    std::string out;
    size_t cursor = 0;
    const auto next_line = [&](size_t from) {
        const size_t e = markdown.find('\n', from);
        return e == std::string_view::npos ? markdown.size() : e + 1;
    };
    while (cursor < markdown.size()) {
        const size_t line_end = next_line(cursor);
        auto line = markdown.substr(cursor, line_end - cursor);
        auto bare = line;
        while (!bare.empty() && (bare.back() == '\n' || bare.back() == '\r' || bare.back() == ' ')) bare.remove_suffix(1);
        size_t n = 0;
        if (!bare.empty() && (bare[0] == '`' || bare[0] == '~'))
            while (n < bare.size() && bare[n] == bare[0]) ++n;
        if (n < 3 || bare.substr(n) != "skowork-ui") {
            out += line;
            cursor = line_end;
            continue;
        }
        // A fence: find its closing line; an unfinished one stays as it is.
        size_t body_end = std::string_view::npos, close_end = 0, scan = line_end;
        while (scan < markdown.size()) {
            const size_t e = next_line(scan);
            auto close = markdown.substr(scan, e - scan);
            while (!close.empty() && (close.back() == '\n' || close.back() == '\r' || close.back() == ' ' || close.back() == '\t')) close.remove_suffix(1);
            size_t count = 0;
            while (count < close.size() && close[count] == bare[0]) ++count;
            if (count >= n && count == close.size()) {
                body_end = scan;
                close_end = e;
                break;
            }
            scan = e;
        }
        if (body_end == std::string_view::npos) {
            out += markdown.substr(cursor);
            break;
        }
        const auto body = markdown.substr(line_end, body_end - line_end);
        const json surface = json::parse(body.begin(), body.end(), nullptr, false);
        if (surface.is_discarded() || !surface.is_object()) {
            out += markdown.substr(cursor, close_end - cursor);  // not JSON: shown as written
        } else {
            std::string text;
            if (surface.contains("components") && surface["components"].is_array())
                for (const auto& c : surface["components"]) readable_component(c, text);
            if (text.empty()) text = str(surface, "summary") + "\n\n";
            if (!out.empty() && !out.ends_with("\n\n")) out += out.ends_with('\n') ? "\n" : "\n\n";
            out += text;
        }
        cursor = close_end;
    }
    return out;
}
}  // namespace wb::ui
