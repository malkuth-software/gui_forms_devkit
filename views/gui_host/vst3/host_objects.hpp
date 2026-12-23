#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <thread>
#include <variant>
#include <vector>

#include "interfaces.hpp"

// What the program gives a plug-in to call: itself, messages with their
// attributes, and a stream held in memory. All of it is for the UI thread.
namespace gui_forms::gui_host::vst3 {

// The program, as a plug-in sees it. Owned by the module it is given to and
// alive until that module has been unloaded, so its references are not
// counted.
class HostContext final : public Steinberg::Vst::IHostApplication {
public:
    // Made on the UI thread.
    HostContext() noexcept : home_(std::this_thread::get_id()) {}
    ~HostContext() = default;
    HostContext(const HostContext&) = delete;
    HostContext& operator=(const HostContext&) = delete;

    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID id, void** object) noexcept override;
    Steinberg::uint32 PLUGIN_API addRef() noexcept override { return 1U; }
    Steinberg::uint32 PLUGIN_API release() noexcept override { return 1U; }
    Steinberg::tresult PLUGIN_API getName(Steinberg::Vst::String128 name) noexcept override;
    // Makes a message or an attribute list, on the UI thread only: what the
    // effects' run allocates would go with the run.
    Steinberg::tresult PLUGIN_API createInstance(Steinberg::TUID class_id, Steinberg::TUID id,
                                                 void** object) noexcept override;

private:
    std::thread::id home_;
};

// The attributes of a message, bounded in number and size.
class AttributeList final : public Steinberg::Vst::IAttributeList {
public:
    AttributeList() = default;
    AttributeList(const AttributeList&) = delete;
    AttributeList& operator=(const AttributeList&) = delete;

    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID id, void** object) noexcept override;
    Steinberg::uint32 PLUGIN_API addRef() noexcept override;
    Steinberg::uint32 PLUGIN_API release() noexcept override;
    Steinberg::tresult PLUGIN_API setInt(AttrID id, Steinberg::int64 value) noexcept override;
    Steinberg::tresult PLUGIN_API getInt(AttrID id, Steinberg::int64& value) noexcept override;
    Steinberg::tresult PLUGIN_API setFloat(AttrID id, double value) noexcept override;
    Steinberg::tresult PLUGIN_API getFloat(AttrID id, double& value) noexcept override;
    Steinberg::tresult PLUGIN_API setString(AttrID id, const Steinberg::Vst::TChar* string) noexcept override;
    Steinberg::tresult PLUGIN_API getString(AttrID id, Steinberg::Vst::TChar* string,
                                            Steinberg::uint32 bytes) noexcept override;
    Steinberg::tresult PLUGIN_API setBinary(AttrID id, const void* data, Steinberg::uint32 bytes) noexcept override;
    Steinberg::tresult PLUGIN_API getBinary(AttrID id, const void*& data, Steinberg::uint32& bytes) noexcept override;

private:
    using Value = std::variant<Steinberg::int64, double, std::u16string, std::vector<char>>;

    // Ends itself with its last reference.
    ~AttributeList() = default;
    [[nodiscard]] Steinberg::tresult put(AttrID id, Value value);
    [[nodiscard]] const Value* find(AttrID id) const noexcept;

    std::atomic<std::uint32_t> references_{1U};
    std::map<std::string, Value, std::less<>> values_{};
};

class Message final : public Steinberg::Vst::IMessage {
public:
    Message() = default;
    Message(const Message&) = delete;
    Message& operator=(const Message&) = delete;

    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID id, void** object) noexcept override;
    Steinberg::uint32 PLUGIN_API addRef() noexcept override;
    Steinberg::uint32 PLUGIN_API release() noexcept override;
    Steinberg::FIDString PLUGIN_API getMessageID() noexcept override { return name_.c_str(); }
    void PLUGIN_API setMessageID(Steinberg::FIDString id) noexcept override;
    Steinberg::Vst::IAttributeList* PLUGIN_API getAttributes() noexcept override { return attributes_.get(); }

private:
    ~Message() = default;

    std::atomic<std::uint32_t> references_{1U};
    std::string name_{};
    Held<Steinberg::Vst::IAttributeList> attributes_{Held<Steinberg::Vst::IAttributeList>::adopt(new AttributeList())};
};

// Bytes a plug-in writes and its other half reads back.
class MemoryStream final : public Steinberg::IBStream {
public:
    MemoryStream() = default;
    MemoryStream(const MemoryStream&) = delete;
    MemoryStream& operator=(const MemoryStream&) = delete;

    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID id, void** object) noexcept override;
    Steinberg::uint32 PLUGIN_API addRef() noexcept override;
    Steinberg::uint32 PLUGIN_API release() noexcept override;
    Steinberg::tresult PLUGIN_API read(void* buffer, Steinberg::int32 bytes, Steinberg::int32* done) noexcept override;
    Steinberg::tresult PLUGIN_API write(void* buffer, Steinberg::int32 bytes, Steinberg::int32* done) noexcept override;
    Steinberg::tresult PLUGIN_API seek(Steinberg::int64 position, Steinberg::int32 mode,
                                       Steinberg::int64* result) noexcept override;
    Steinberg::tresult PLUGIN_API tell(Steinberg::int64* position) noexcept override;

private:
    ~MemoryStream() = default;

    std::atomic<std::uint32_t> references_{1U};
    std::vector<char> bytes_{};
    // Never past the end.
    std::size_t place_{};
};

} // namespace gui_forms::gui_host::vst3
