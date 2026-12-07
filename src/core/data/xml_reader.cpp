#include "core/data/xml_reader.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "core/data/load_error.hpp"

namespace wh40k::core {

namespace {

// A parsed element before it is turned into JSON.
struct XmlElement {
    std::string name;
    std::vector<std::pair<std::string, std::string>> attributes;
    std::vector<XmlElement> children;
    std::string text;  // the character data directly inside it, concatenated
};

bool is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

bool is_name_char(char c) {
    const auto u = static_cast<unsigned char>(c);
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == ':' ||
           c == '-' || c == '.' || u >= 0x80;
}

void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

class Parser {
public:
    Parser(std::string_view text, std::string_view where) : s_(text), where_(where) {}

    XmlElement document() {
        if (s_.substr(0, 3) == "\xEF\xBB\xBF") pos_ = 3;  // a UTF-8 byte order mark
        misc();
        if (pos_ >= s_.size() || s_[pos_] != '<') fail("no root element");
        XmlElement root = element();
        misc();
        if (pos_ != s_.size()) fail("content after the root element");
        return root;
    }

private:
    [[noreturn]] void fail(const std::string& what) const {
        std::size_t line = 1;
        for (std::size_t i = 0; i < pos_ && i < s_.size(); ++i) line += s_[i] == '\n' ? 1 : 0;
        throw DataError(std::string(where_) + ": malformed XML at line " + std::to_string(line) + ": " + what);
    }

    bool starts(std::string_view lit) const { return s_.substr(pos_, lit.size()) == lit; }

    void skip_to(std::string_view end, const char* what) {
        const std::size_t at = s_.find(end, pos_);
        if (at == std::string_view::npos) fail(std::string("unterminated ") + what);
        pos_ = at + end.size();
    }

    void spaces() {
        while (pos_ < s_.size() && is_space(s_[pos_])) ++pos_;
    }

    // Comments, processing instructions, a DOCTYPE and white space outside the root element.
    void misc() {
        for (;;) {
            spaces();
            if (starts("<!--")) {
                skip_to("-->", "comment");
            } else if (starts("<?")) {
                skip_to("?>", "processing instruction");
            } else if (starts("<!DOCTYPE")) {
                if (s_.find('[', pos_) < s_.find('>', pos_)) fail("a DOCTYPE with an internal subset");
                skip_to(">", "DOCTYPE");
            } else {
                return;
            }
        }
    }

    std::string name() {
        const std::size_t start = pos_;
        while (pos_ < s_.size() && is_name_char(s_[pos_])) ++pos_;
        if (pos_ == start) fail("a name expected");
        return std::string(s_.substr(start, pos_ - start));
    }

    // Character data up to `stop`, with entities and character references replaced.
    std::string chars(char stop) {
        std::string out;
        while (pos_ < s_.size() && s_[pos_] != stop) {
            if (stop != '<' && s_[pos_] == '<') fail("'<' in an attribute value");
            if (s_[pos_] != '&') {
                out += s_[pos_++];
                continue;
            }
            const std::size_t semi = s_.find(';', pos_);
            if (semi == std::string_view::npos || semi - pos_ > 12) fail("an unterminated entity");
            const std::string_view ent = s_.substr(pos_ + 1, semi - pos_ - 1);
            if (ent == "amp") {
                out += '&';
            } else if (ent == "lt") {
                out += '<';
            } else if (ent == "gt") {
                out += '>';
            } else if (ent == "quot") {
                out += '"';
            } else if (ent == "apos") {
                out += '\'';
            } else if (ent.size() >= 2 && ent[0] == '#') {
                const bool hex = ent[1] == 'x';
                std::uint32_t cp = 0;
                const std::string_view digits = ent.substr(hex ? 2 : 1);
                if (digits.empty()) fail("an empty character reference");
                for (char c : digits) {
                    std::uint32_t d = 0;
                    if (c >= '0' && c <= '9') {
                        d = static_cast<std::uint32_t>(c - '0');
                    } else if (hex && c >= 'a' && c <= 'f') {
                        d = static_cast<std::uint32_t>(c - 'a' + 10);
                    } else if (hex && c >= 'A' && c <= 'F') {
                        d = static_cast<std::uint32_t>(c - 'A' + 10);
                    } else {
                        fail("a bad character reference");
                    }
                    cp = cp * (hex ? 16u : 10u) + d;
                    if (cp > 0x10FFFF) fail("a character reference out of range");
                }
                append_utf8(out, cp);
            } else {
                fail("an unknown entity '&" + std::string(ent) + ";'");
            }
            pos_ = semi + 1;
        }
        return out;
    }

    XmlElement element() {
        ++pos_;  // '<'
        XmlElement e;
        e.name = name();
        for (;;) {
            const std::size_t before = pos_;
            spaces();
            if (pos_ >= s_.size()) fail("an unterminated start tag <" + e.name + ">");
            if (starts("/>")) {
                pos_ += 2;
                return e;
            }
            if (s_[pos_] == '>') {
                ++pos_;
                break;
            }
            if (pos_ == before) fail("white space expected before an attribute of <" + e.name + ">");
            std::string key = name();
            spaces();
            if (pos_ >= s_.size() || s_[pos_] != '=') fail("'=' expected after attribute " + key);
            ++pos_;
            spaces();
            if (pos_ >= s_.size() || (s_[pos_] != '"' && s_[pos_] != '\'')) fail("a quoted value expected");
            const char quote = s_[pos_++];
            std::string value = chars(quote);
            if (pos_ >= s_.size()) fail("an unterminated attribute value");
            ++pos_;
            for (const auto& [k, v] : e.attributes) {
                if (k == key) fail("attribute " + key + " repeated on <" + e.name + ">");
            }
            e.attributes.emplace_back(std::move(key), std::move(value));
        }
        // Content.
        for (;;) {
            if (pos_ >= s_.size()) fail("<" + e.name + "> is not closed");
            if (starts("</")) {
                pos_ += 2;
                const std::string end = name();
                if (end != e.name) fail("</" + end + "> closes <" + e.name + ">");
                spaces();
                if (pos_ >= s_.size() || s_[pos_] != '>') fail("'>' expected after </" + end);
                ++pos_;
                return e;
            }
            if (starts("<!--")) {
                skip_to("-->", "comment");
            } else if (starts("<![CDATA[")) {
                const std::size_t start = pos_ + 9;
                skip_to("]]>", "CDATA section");
                e.text += std::string(s_.substr(start, pos_ - 3 - start));
            } else if (starts("<?")) {
                skip_to("?>", "processing instruction");
            } else if (s_[pos_] == '<') {
                if (depth_ >= 200) fail("elements nested too deep");
                ++depth_;
                e.children.push_back(element());
                --depth_;
            } else {
                e.text += chars('<');
            }
        }
    }

    std::string_view s_;
    std::string_view where_;
    std::size_t pos_ = 0;
    int depth_ = 0;
};

bool blank(const std::string& text) {
    for (char c : text) {
        if (!is_space(c)) return false;
    }
    return true;
}

nlohmann::json to_value(const XmlElement& e);

// A container: no attributes, no text, and its element children (if any) all of one name.
bool is_container(const XmlElement& e) {
    if (!e.attributes.empty() || !blank(e.text)) return false;
    for (const XmlElement& c : e.children) {
        if (c.name != e.children.front().name) return false;
    }
    return true;
}

nlohmann::json to_value(const XmlElement& e) {
    if (e.attributes.empty() && e.children.empty() && !blank(e.text)) return e.text;  // text only: a string
    nlohmann::json j = nlohmann::json::object();
    for (const auto& [k, v] : e.attributes) j[k] = v;
    std::vector<std::string> repeated;  // children met more than once outside a container
    for (const XmlElement& c : e.children) {
        nlohmann::json value;
        if (is_container(c)) {
            value = nlohmann::json::array();
            for (const XmlElement& g : c.children) value.push_back(to_value(g));
        } else {
            value = to_value(c);
        }
        if (!j.contains(c.name)) {
            j[c.name] = std::move(value);
            continue;
        }
        // A repeated child: its values collected in an array, in document order.
        nlohmann::json& slot = j[c.name];
        bool seen = false;
        for (const std::string& r : repeated) seen = seen || r == c.name;
        if (!seen) {
            slot = nlohmann::json::array({slot});
            repeated.push_back(c.name);
        }
        slot.push_back(std::move(value));
    }
    if (!blank(e.text)) j["$text"] = e.text;
    return j;
}

}  // namespace

nlohmann::json xml_to_json(std::string_view text, std::string_view where) {
    Parser p(text, where);
    const XmlElement root = p.document();
    nlohmann::json out = nlohmann::json::object();
    out[root.name] = to_value(root);
    return out;
}

}  // namespace wh40k::core
