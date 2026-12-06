// SPDX-License-Identifier: MIT
#pragma once
// The book of GUI.Forms for an agent: four read-only tools Pocket Reference
// registers with GUI.Forms' model tools (gui_forms/automation/tools/
// model_tools.hpp), served on the program's MCP doors beside its other
// tools. They share the prefix reference_, so the toolkit's help shows them
// as one group, reference.outline and the rest.
//
//   reference_outline {address?, depth?}   what lies under an address
//   reference_read    {address, offset?, budget?, deep?}
//                                          the text at an address, in pieces
//                                          a byte budget bounds
//   reference_search  {query, scope?, group?, cursor?, limit?}
//                                          names and words, in labelled groups
//   reference_symbol  {name}               a C++ symbol: its declaration, the
//                                          section that documents it and its
//                                          members, from the pack alone
//
// A reply is text in tab-separated rows, each beginning with its kind, the
// first `generation <version>+<commit>`, the last `ok <call>` or
// `error <message>`; the same rows come as structured content,
// {"rows":[[...],...]}. Their rows are tools/reference_oracle.py's.
#include "reference_document.hpp"
#include "reference_index.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace pocket_reference {

// What the window and the tools read: the book and its index, made once
// when the pack is opened and never changed after. Shared: the tools hold it
// for the length of a call, which may outlast the window's hold on it.
struct ReferenceContent final {
    Book book;
    ReferenceIndex index;
};

// The book and the index built from it.
[[nodiscard]] std::shared_ptr<const ReferenceContent> make_reference_content(Book book);

// One argument of a tool call: a string, an integer or a boolean (JSON's
// null is an argument not given).
struct ToolArgument final {
    std::string name;
    std::variant<std::string, std::int64_t, bool> value;
};

// A call's arguments, read from its JSON object, or why they could not be.
class ToolArgumentsRead final {
  public:
    [[nodiscard]] static ToolArgumentsRead read(std::vector<ToolArgument> arguments);
    [[nodiscard]] static ToolArgumentsRead refused(std::string reason);
    [[nodiscard]] const std::vector<ToolArgument> *arguments() const noexcept;
    [[nodiscard]] const std::string *refusal() const noexcept;

  private:
    explicit ToolArgumentsRead(std::variant<std::vector<ToolArgument>, std::string> state)
        : state_(std::move(state)) {}
    std::variant<std::vector<ToolArgument>, std::string> state_;
};

// Reads one flat JSON object of strings, integers, booleans and nulls (the
// four tools take nothing else). Bounded by the text it reads; nested
// values, fractions and repeated names are refused.
[[nodiscard]] ToolArgumentsRead read_tool_arguments(std::string_view json);

// Runs the tool `tool` on `index`. A wrong or missing argument is a reply
// ending `error`, like every other refusal of the calls.
[[nodiscard]] Reply call_reference_tool(const ReferenceIndex &index, std::string_view tool,
                                        const std::vector<ToolArgument> &arguments);

// Registers the four tools for as long as it lives, over `content`. One at a
// time: the tools are process-wide, like their names.
//
// Threads: the tools run on the transport's thread
// (ModelToolThread::any), so an answer never waits on a frame. That is safe
// because what they read is immutable: the content is made whole before it
// is published to them and no member of Book or ReferenceIndex changes it
// after. Lifetime: the toolkit does not wait for a running call when a tool
// is unregistered, so the tools' context is not this object but a holder
// that lives for the process, from which each call takes its own share of
// the content; withdrawing the content (this object's destructor) leaves a
// running call its share.
class ReferenceTools final {
  public:
    explicit ReferenceTools(std::shared_ptr<const ReferenceContent> content);
    ~ReferenceTools();
    ReferenceTools(const ReferenceTools &) = delete;
    ReferenceTools &operator=(const ReferenceTools &) = delete;

    // How many of the four the toolkit accepted.
    [[nodiscard]] std::size_t registered() const noexcept { return registered_; }

  private:
    std::size_t registered_{};
};

} // namespace pocket_reference
