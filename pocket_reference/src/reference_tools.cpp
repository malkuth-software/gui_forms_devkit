// SPDX-License-Identifier: MIT
#include "reference_tools.hpp"

#include <gui_forms/automation/tools/model_tools.hpp>

#include <array>
#include <cstdio>
#include <limits>
#include <mutex>

namespace pocket_reference {
namespace {

namespace automation = gui_forms::automation;

constexpr std::int64_t default_budget = 4000;

// ---------------------------------------------------------------- the content the tools read

// What the tools read, held for the process: a call on the transport's
// thread may still be running when the tools are unregistered (the
// toolkit's registry does not wait for it), so what it reads must outlive
// every registration. The tools take no context; each call takes its own
// share of the content from here under the lock and reads it after
// releasing the lock.
class ToolContent final {
  public:
    void publish(std::shared_ptr<const ReferenceContent> content) {
        const std::lock_guard<std::mutex> held(lock_);
        content_ = std::move(content);
    }
    [[nodiscard]] std::shared_ptr<const ReferenceContent> share() {
        const std::lock_guard<std::mutex> held(lock_);
        std::shared_ptr<const ReferenceContent> shared = content_;
        return shared;
    }

  private:
    std::mutex lock_;
    std::shared_ptr<const ReferenceContent> content_;
};

// Made on first use; destroyed after main returns, by when the
// application's shutdown has ended every transport thread.
ToolContent &tool_content() {
    static ToolContent held;
    return held;
}

// ---------------------------------------------------------------- the arguments

// A reader of one flat JSON object. It walks the text once, keeps no
// recursion (nothing nests) and allocates only the values it keeps.
class ArgumentReader final {
  public:
    explicit ArgumentReader(std::string_view text) : text_(text) {}

    [[nodiscard]] ToolArgumentsRead read() {
        std::vector<ToolArgument> arguments;
        skip_space();
        if (at_ == text_.size())
            return ToolArgumentsRead::read(std::move(arguments));
        if (!take('{'))
            return ToolArgumentsRead::refused("the arguments are not a JSON object");
        skip_space();
        if (take('}'))
            return finish(std::move(arguments));
        while (true) {
            std::string name;
            if (!read_string(name))
                return ToolArgumentsRead::refused(problem_.empty() ? "a member's name is not a string" : problem_);
            for (const ToolArgument &seen : arguments) {
                if (seen.name == name)
                    return ToolArgumentsRead::refused("the argument " + name + " is given twice");
            }
            skip_space();
            if (!take(':'))
                return ToolArgumentsRead::refused("no ':' after the name " + name);
            skip_space();
            if (at_ >= text_.size())
                return ToolArgumentsRead::refused("the arguments end early");
            const char c = text_[at_];
            if (c == '"') {
                std::string value;
                if (!read_string(value))
                    return ToolArgumentsRead::refused(problem_);
                arguments.push_back(ToolArgument{std::move(name), std::move(value)});
            } else if (c == '-' || (c >= '0' && c <= '9')) {
                std::int64_t value = 0;
                if (!read_integer(value))
                    return ToolArgumentsRead::refused(problem_ + " (the argument " + name + ")");
                arguments.push_back(ToolArgument{std::move(name), value});
            } else if (take_word("true")) {
                arguments.push_back(ToolArgument{std::move(name), true});
            } else if (take_word("false")) {
                arguments.push_back(ToolArgument{std::move(name), false});
            } else if (take_word("null")) {
                // An argument given as null is one not given.
            } else if (c == '{' || c == '[') {
                return ToolArgumentsRead::refused("the argument " + name + " holds a nested value");
            } else {
                return ToolArgumentsRead::refused("the argument " + name + " is not a JSON value");
            }
            skip_space();
            if (take('}'))
                return finish(std::move(arguments));
            if (!take(','))
                return ToolArgumentsRead::refused("no ',' or '}' after the argument");
            skip_space();
        }
    }

  private:
    [[nodiscard]] ToolArgumentsRead finish(std::vector<ToolArgument> arguments) {
        skip_space();
        if (at_ != text_.size())
            return ToolArgumentsRead::refused("text after the arguments' object");
        return ToolArgumentsRead::read(std::move(arguments));
    }

    void skip_space() noexcept {
        while (at_ < text_.size() &&
               (text_[at_] == ' ' || text_[at_] == '\t' || text_[at_] == '\n' || text_[at_] == '\r'))
            ++at_;
    }

    bool take(char wanted) noexcept {
        if (at_ < text_.size() && text_[at_] == wanted) {
            ++at_;
            return true;
        }
        return false;
    }

    bool take_word(std::string_view word) noexcept {
        if (text_.substr(at_, word.size()) != word)
            return false;
        at_ += word.size();
        return true;
    }

    // Four hex digits from at_, or false.
    bool read_hex(std::uint32_t &value) noexcept {
        if (text_.size() - at_ < 4U)
            return false;
        value = 0U;
        for (std::size_t k = 0U; k < 4U; ++k) {
            const char c = text_[at_ + k];
            std::uint32_t digit = 0U;
            if (c >= '0' && c <= '9')
                digit = static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f')
                digit = static_cast<std::uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                digit = static_cast<std::uint32_t>(c - 'A' + 10);
            else
                return false;
            value = value * 16U + digit;
        }
        at_ += 4U;
        return true;
    }

    static void append_utf8(std::string &out, std::uint32_t scalar) {
        if (scalar < 0x80U) {
            out.push_back(static_cast<char>(scalar));
        } else if (scalar < 0x800U) {
            out.push_back(static_cast<char>(0xC0U | (scalar >> 6U)));
            out.push_back(static_cast<char>(0x80U | (scalar & 0x3FU)));
        } else if (scalar < 0x10000U) {
            out.push_back(static_cast<char>(0xE0U | (scalar >> 12U)));
            out.push_back(static_cast<char>(0x80U | ((scalar >> 6U) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | (scalar & 0x3FU)));
        } else {
            out.push_back(static_cast<char>(0xF0U | (scalar >> 18U)));
            out.push_back(static_cast<char>(0x80U | ((scalar >> 12U) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | ((scalar >> 6U) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | (scalar & 0x3FU)));
        }
    }

    bool read_string(std::string &out) {
        problem_.clear();
        if (!take('"'))
            return false;
        while (at_ < text_.size()) {
            const char c = text_[at_];
            ++at_;
            if (c == '"')
                return true;
            if (static_cast<unsigned char>(c) < 0x20U) {
                problem_ = "a control character inside a string";
                return false;
            }
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (at_ >= text_.size())
                break;
            const char escaped = text_[at_];
            ++at_;
            switch (escaped) {
            case '"':
            case '\\':
            case '/':
                out.push_back(escaped);
                break;
            case 'b':
                out.push_back('\b');
                break;
            case 'f':
                out.push_back('\f');
                break;
            case 'n':
                out.push_back('\n');
                break;
            case 'r':
                out.push_back('\r');
                break;
            case 't':
                out.push_back('\t');
                break;
            case 'u': {
                std::uint32_t unit = 0U;
                if (!read_hex(unit)) {
                    problem_ = "a \\u escape without four hex digits";
                    return false;
                }
                if (unit >= 0xD800U && unit <= 0xDBFFU) {
                    std::uint32_t low = 0U;
                    if (!take('\\') || !take('u') || !read_hex(low) || low < 0xDC00U || low > 0xDFFFU) {
                        problem_ = "an unpaired surrogate in a \\u escape";
                        return false;
                    }
                    unit = 0x10000U + ((unit - 0xD800U) << 10U) + (low - 0xDC00U);
                } else if (unit >= 0xDC00U && unit <= 0xDFFFU) {
                    problem_ = "an unpaired surrogate in a \\u escape";
                    return false;
                }
                append_utf8(out, unit);
                break;
            }
            default:
                problem_ = "an escape JSON does not have";
                return false;
            }
        }
        problem_ = "a string that is not closed";
        return false;
    }

    bool read_integer(std::int64_t &value) {
        const bool negative = take('-');
        const std::size_t first = at_;
        std::uint64_t magnitude = 0U;
        constexpr std::uint64_t limit = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
        while (at_ < text_.size() && text_[at_] >= '0' && text_[at_] <= '9') {
            const std::uint64_t digit = static_cast<std::uint64_t>(text_[at_] - '0');
            if (magnitude > (limit - digit) / 10U) {
                problem_ = "an integer too large";
                return false;
            }
            magnitude = magnitude * 10U + digit;
            ++at_;
        }
        if (at_ == first) {
            problem_ = "a '-' with no digits";
            return false;
        }
        if (at_ < text_.size() && (text_[at_] == '.' || text_[at_] == 'e' || text_[at_] == 'E')) {
            problem_ = "a number that is not an integer";
            return false;
        }
        value = negative ? -static_cast<std::int64_t>(magnitude) : static_cast<std::int64_t>(magnitude);
        return true;
    }

    std::string_view text_;
    std::size_t at_{};
    std::string problem_;
};

// ---------------------------------------------------------------- the calls

enum class ArgumentType : std::uint8_t {
    text,
    integer,
    boolean,
};

struct ArgumentSpec final {
    std::string_view name;
    ArgumentType type{ArgumentType::text};
};

struct ToolSpec final {
    std::string_view name;
    std::string_view required;
    std::array<ArgumentSpec, 5> arguments;
    std::size_t argument_count{};
};

constexpr std::array<ToolSpec, 4> tool_specs{{
    {"reference_outline", "", {{{"address", ArgumentType::text}, {"depth", ArgumentType::integer}}}, 2U},
    {"reference_read",
     "address",
     {{{"address", ArgumentType::text},
       {"offset", ArgumentType::integer},
       {"budget", ArgumentType::integer},
       {"deep", ArgumentType::boolean}}},
     4U},
    {"reference_search",
     "query",
     {{{"query", ArgumentType::text},
       {"scope", ArgumentType::text},
       {"group", ArgumentType::text},
       {"cursor", ArgumentType::text},
       {"limit", ArgumentType::integer}}},
     5U},
    {"reference_symbol", "name", {{{"name", ArgumentType::text}}}, 1U},
}};

const ToolArgument *find_argument(const std::vector<ToolArgument> &arguments, std::string_view name) noexcept {
    for (const ToolArgument &argument : arguments) {
        if (argument.name == name)
            return &argument;
    }
    return nullptr;
}
// A borrow of the arguments: never of a temporary.
const ToolArgument *find_argument(std::vector<ToolArgument> &&arguments, std::string_view name) = delete;

std::string text_argument(const std::vector<ToolArgument> &arguments, std::string_view name) {
    const ToolArgument *found = find_argument(arguments, name);
    const std::string *value = found == nullptr ? nullptr : std::get_if<std::string>(&(*found).value);
    return value == nullptr ? std::string() : *value;
}

std::int64_t integer_argument(const std::vector<ToolArgument> &arguments, std::string_view name,
                              std::int64_t otherwise) noexcept {
    const ToolArgument *found = find_argument(arguments, name);
    const std::int64_t *value = found == nullptr ? nullptr : std::get_if<std::int64_t>(&(*found).value);
    return value == nullptr ? otherwise : *value;
}

bool boolean_argument(const std::vector<ToolArgument> &arguments, std::string_view name) noexcept {
    const ToolArgument *found = find_argument(arguments, name);
    const bool *value = found == nullptr ? nullptr : std::get_if<bool>(&(*found).value);
    return value != nullptr && *value;
}

bool holds_type(const ToolArgument &argument, ArgumentType type) noexcept {
    switch (type) {
    case ArgumentType::text:
        return std::holds_alternative<std::string>(argument.value);
    case ArgumentType::integer:
        return std::holds_alternative<std::int64_t>(argument.value);
    case ArgumentType::boolean:
        return std::holds_alternative<bool>(argument.value);
    }
    return false;
}

std::string_view type_words(ArgumentType type) noexcept {
    switch (type) {
    case ArgumentType::text:
        return "a string";
    case ArgumentType::integer:
        return "an integer";
    case ArgumentType::boolean:
        return "true or false";
    }
    return "a string";
}

// ---------------------------------------------------------------- the tools as the toolkit sees them

void answer(std::string_view tool, const automation::ModelToolCall &call, automation::ModelToolReply &reply) {
    const std::shared_ptr<const ReferenceContent> content = tool_content().share();
    if (content == nullptr) {
        reply.fail(automation::ModelToolError::window_gone, "The book is closed.",
                   "Pocket Reference is starting or shutting down; call again while it runs.");
        return;
    }
    const std::string_view json = call.arguments_json == nullptr
                                      ? std::string_view()
                                      : std::string_view(call.arguments_json, call.arguments_bytes);
    const ToolArgumentsRead read = read_tool_arguments(json);
    const std::string *refusal = read.refusal();
    const Reply answered = refusal != nullptr
                               ? (*content).index.refuse("the arguments are not one flat JSON object: " + *refusal)
                               : call_reference_tool((*content).index, tool, *read.arguments());
    const std::string text = reply_text(answered);
    const std::string structured = reply_json(answered);
    if (!reply.text(text.data(), text.size()) || !reply.structured(structured.data(), structured.size()))
        reply.fail(automation::ModelToolError::internal, "The reply passes the toolkit's limit of 4 MiB.",
                   "Ask for less: a smaller depth, budget or limit.");
}

void outline_tool(void *context, const automation::ModelToolCall &call, automation::ModelToolReply &reply) {
    static_cast<void>(context);
    answer("reference_outline", call, reply);
}

void read_tool(void *context, const automation::ModelToolCall &call, automation::ModelToolReply &reply) {
    static_cast<void>(context);
    answer("reference_read", call, reply);
}

void search_tool(void *context, const automation::ModelToolCall &call, automation::ModelToolReply &reply) {
    static_cast<void>(context);
    answer("reference_search", call, reply);
}

void symbol_tool(void *context, const automation::ModelToolCall &call, automation::ModelToolReply &reply) {
    static_cast<void>(context);
    answer("reference_symbol", call, reply);
}

struct Registration final {
    const char *name;
    const char *title;
    const char *description;
    const char *schema;
    automation::ModelToolHandler handler;
};

constexpr std::array<Registration, 4> registrations{{
    {"reference_outline", "Outline the book of GUI.Forms",
     "What lies under an address in the book of GUI.Forms: one row a child (its depth below, address, title, how "
     "many sections and bytes of text are inside). Start at gui.forms. An address is a dotted path "
     "(gui.forms.guide.painting-and-damage) or a C++ qualified name (gui_forms::LiveSurface). Rows are "
     "tab-separated, each beginning with its kind; the first names the content's generation, the last is ok or "
     "error.",
     "{\"type\":\"object\",\"properties\":{\"address\":{\"type\":\"string\"},\"depth\":{\"type\":\"integer\","
     "\"minimum\":1}},\"additionalProperties\":false}",
     &outline_tool},
    {"reference_read", "Read the book of GUI.Forms",
     "The text at an address in the book of GUI.Forms, in bounded pieces: give a byte budget (200 to 65536, 4000 "
     "by default); the extent row says where the next piece starts (pass it as offset) and whether there is more. "
     "deep reads the sections under the address too; otherwise below rows name them.",
     "{\"type\":\"object\",\"properties\":{\"address\":{\"type\":\"string\"},\"offset\":{\"type\":\"integer\","
     "\"minimum\":0},\"budget\":{\"type\":\"integer\"},\"deep\":{\"type\":\"boolean\"}},\"required\":[\"address\"],"
     "\"additionalProperties\":false}",
     &read_tool},
    {"reference_search", "Search the book of GUI.Forms",
     "Find names and words in the book of GUI.Forms. Results come in labelled groups in document order (the "
     "address typed, exact name, name begins with it, name one letter away, words in a title, the phrase, all "
     "words in one paragraph, all words in one section, related by phrasing), each hit saying why it is there; "
     "the searched row gives every group's count and says the search is complete. scope is an address to search "
     "under; group and cursor (from a more row) page one group; limit is hits a group (1 to 50, 5 by default).",
     "{\"type\":\"object\",\"properties\":{\"query\":{\"type\":\"string\"},\"scope\":{\"type\":\"string\"},"
     "\"group\":{\"type\":\"string\"},\"cursor\":{\"type\":\"string\"},\"limit\":{\"type\":\"integer\"}},"
     "\"required\":[\"query\"],\"additionalProperties\":false}",
     &search_tool},
    {"reference_symbol", "A GUI.Forms symbol",
     "A C++ symbol of GUI.Forms by its name or qualified name: its declaration, the section that documents it (its "
     "address and place in the book) and its members.",
     "{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"}},\"required\":[\"name\"],"
     "\"additionalProperties\":false}",
     &symbol_tool},
}};

} // namespace

std::shared_ptr<const ReferenceContent> make_reference_content(Book book) {
    std::shared_ptr<ReferenceContent> made = std::make_shared<ReferenceContent>(ReferenceContent{std::move(book), {}});
    (*made).index = ReferenceIndex::build((*made).book);
    std::shared_ptr<const ReferenceContent> content = std::move(made);
    return content;
}

ToolArgumentsRead ToolArgumentsRead::read(std::vector<ToolArgument> arguments) {
    ToolArgumentsRead made{std::variant<std::vector<ToolArgument>, std::string>(
        std::in_place_type<std::vector<ToolArgument>>, std::move(arguments))};
    return made;
}

ToolArgumentsRead ToolArgumentsRead::refused(std::string reason) {
    ToolArgumentsRead made{
        std::variant<std::vector<ToolArgument>, std::string>(std::in_place_type<std::string>, std::move(reason))};
    return made;
}

const std::vector<ToolArgument> *ToolArgumentsRead::arguments() const noexcept {
    return std::get_if<std::vector<ToolArgument>>(&state_);
}

const std::string *ToolArgumentsRead::refusal() const noexcept { return std::get_if<std::string>(&state_); }

ToolArgumentsRead read_tool_arguments(std::string_view json) {
    ArgumentReader reader(json);
    return reader.read();
}

Reply call_reference_tool(const ReferenceIndex &index, std::string_view tool,
                          const std::vector<ToolArgument> &arguments) {
    const ToolSpec *spec = nullptr;
    for (const ToolSpec &each : tool_specs) {
        if (each.name == tool)
            spec = &each;
    }
    if (spec == nullptr)
        return index.refuse("no such tool: " + std::string(tool));
    for (const ToolArgument &argument : arguments) {
        const ArgumentSpec *known = nullptr;
        for (std::size_t k = 0U; k < (*spec).argument_count; ++k) {
            if ((*spec).arguments[k].name == argument.name)
                known = &(*spec).arguments[k];
        }
        if (known == nullptr) {
            std::string names;
            for (std::size_t k = 0U; k < (*spec).argument_count; ++k) {
                if (k > 0U)
                    names += ", ";
                names += (*spec).arguments[k].name;
            }
            return index.refuse("no argument " + argument.name + "; " + std::string(tool) + " takes " + names);
        }
        if (!holds_type(argument, (*known).type))
            return index.refuse("the argument " + argument.name + " must be " + std::string(type_words((*known).type)));
    }
    if (!(*spec).required.empty() && text_argument(arguments, (*spec).required).empty())
        return index.refuse("the argument " + std::string((*spec).required) + " is required");
    if (tool == "reference_outline") {
        const std::string address = text_argument(arguments, "address");
        return index.outline(address.empty() ? std::string_view("gui.forms") : std::string_view(address),
                             integer_argument(arguments, "depth", 1));
    }
    if (tool == "reference_read")
        return index.read(text_argument(arguments, "address"), integer_argument(arguments, "offset", 0),
                          integer_argument(arguments, "budget", default_budget), boolean_argument(arguments, "deep"));
    if (tool == "reference_search") {
        SearchRequest request{};
        request.query = text_argument(arguments, "query");
        request.scope = text_argument(arguments, "scope");
        request.group = text_argument(arguments, "group");
        request.cursor = text_argument(arguments, "cursor");
        const std::int64_t limit = integer_argument(arguments, "limit", static_cast<std::int64_t>(default_search_limit));
        request.limit = limit > 0 ? static_cast<std::size_t>(limit) : 0U;
        return index.search(request);
    }
    return index.symbol(text_argument(arguments, "name"));
}

ReferenceTools::ReferenceTools(std::shared_ptr<const ReferenceContent> content) {
    tool_content().publish(std::move(content));
    for (const Registration &each : registrations) {
        automation::ModelToolSpec spec{};
        spec.name = each.name;
        spec.title = each.title;
        spec.description = each.description;
        spec.input_schema = each.schema;
        spec.access = automation::ModelToolAccess::read_only;
        spec.thread = automation::ModelToolThread::any;
        const automation::ModelToolRegistration result = automation::register_model_tool(spec, each.handler, nullptr);
        if (result == automation::ModelToolRegistration::added)
            ++registered_;
        else
            std::fprintf(stderr, "Pocket Reference: tool %s not registered: %s\n", each.name,
                         automation::model_tool_registration_name(result));
    }
}

ReferenceTools::~ReferenceTools() {
    if (registered_ > 0U) {
        for (const Registration &each : registrations)
            static_cast<void>(automation::unregister_model_tool(each.name));
    }
    tool_content().publish(nullptr);
}

} // namespace pocket_reference
