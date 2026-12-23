#include "host_objects.hpp"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

namespace gui_forms::gui_host::vst3 {
namespace {

using Steinberg::int32;
using Steinberg::int64;
using Steinberg::kInvalidArgument;
using Steinberg::kNoInterface;
using Steinberg::kOutOfMemory;
using Steinberg::kResultFalse;
using Steinberg::kResultOk;
using Steinberg::tresult;
using Steinberg::TUID;
using Steinberg::uint32;
using Steinberg::Vst::TChar;

constexpr std::string_view host_name = "GUI_Host";
constexpr std::size_t maximum_attributes = 256U;
constexpr std::size_t maximum_attribute_bytes = 16U * 1024U * 1024U;
constexpr std::size_t maximum_stream_bytes = 64U * 1024U * 1024U;

[[nodiscard]] uint32 count_up(std::atomic<std::uint32_t>& references) noexcept {
    const uint32 now = references.fetch_add(1U, std::memory_order_relaxed) + 1U;
    return now;
}

// What is left after one reference is given back; the caller ends the object
// at 0.
[[nodiscard]] uint32 count_down(std::atomic<std::uint32_t>& references) noexcept {
    const uint32 left = references.fetch_sub(1U, std::memory_order_acq_rel) - 1U;
    return left;
}

} // namespace

// -- the program --------------------------------------------------------------------------

tresult HostContext::queryInterface(const TUID id, void** object) noexcept {
    const tresult answered =
        answer<Steinberg::Vst::IHostApplication>(*this, Steinberg::Vst::IHostApplication_iid, id, object);
    return answered;
}

tresult HostContext::getName(Steinberg::Vst::String128 name) noexcept {
    if (name == nullptr) {
        return kInvalidArgument;
    }
    for (std::size_t index = 0U; index < host_name.size(); ++index) {
        name[index] = static_cast<TChar>(host_name[index]);
    }
    name[host_name.size()] = u'\0';
    return kResultOk;
}

tresult HostContext::createInstance(TUID class_id, TUID id, void** object) noexcept {
    if (object == nullptr) {
        return kInvalidArgument;
    }
    *object = nullptr;
    if (class_id == nullptr || id == nullptr) {
        return kInvalidArgument;
    }
    if (std::this_thread::get_id() != home_) {
        return kResultFalse;
    }
    if (same_id(class_id, Steinberg::Vst::IMessage_iid) && same_id(id, Steinberg::Vst::IMessage_iid)) {
        Steinberg::Vst::IMessage* const made = new Message();
        *object = made;
        return kResultOk;
    }
    if (same_id(class_id, Steinberg::Vst::IAttributeList_iid) && same_id(id, Steinberg::Vst::IAttributeList_iid)) {
        Steinberg::Vst::IAttributeList* const made = new AttributeList();
        *object = made;
        return kResultOk;
    }
    return kNoInterface;
}

// -- attributes ---------------------------------------------------------------------------

tresult AttributeList::queryInterface(const TUID id, void** object) noexcept {
    const tresult answered =
        answer<Steinberg::Vst::IAttributeList>(*this, Steinberg::Vst::IAttributeList_iid, id, object);
    return answered;
}

uint32 AttributeList::addRef() noexcept { return count_up(references_); }

uint32 AttributeList::release() noexcept {
    const uint32 left = count_down(references_);
    if (left == 0U) {
        delete this;
    }
    return left;
}

tresult AttributeList::put(AttrID id, Value value) {
    if (id == nullptr) {
        return kInvalidArgument;
    }
    const std::string_view name(id);
    if (values_.size() >= maximum_attributes && !values_.contains(name)) {
        return kOutOfMemory;
    }
    values_.insert_or_assign(std::string(name), std::move(value));
    return kResultOk;
}

const AttributeList::Value* AttributeList::find(AttrID id) const noexcept {
    if (id == nullptr) {
        return nullptr;
    }
    const std::map<std::string, Value, std::less<>>::const_iterator found = values_.find(std::string_view(id));
    if (found == values_.end()) {
        return nullptr;
    }
    return &(*found).second;
}

tresult AttributeList::setInt(AttrID id, int64 value) noexcept { return put(id, Value(value)); }

tresult AttributeList::getInt(AttrID id, int64& value) noexcept {
    const Value* const held = find(id);
    const int64* const number = held == nullptr ? nullptr : std::get_if<int64>(held);
    if (number == nullptr) {
        return kResultFalse;
    }
    value = *number;
    return kResultOk;
}

tresult AttributeList::setFloat(AttrID id, double value) noexcept { return put(id, Value(value)); }

tresult AttributeList::getFloat(AttrID id, double& value) noexcept {
    const Value* const held = find(id);
    const double* const number = held == nullptr ? nullptr : std::get_if<double>(held);
    if (number == nullptr) {
        return kResultFalse;
    }
    value = *number;
    return kResultOk;
}

tresult AttributeList::setString(AttrID id, const TChar* string) noexcept {
    if (string == nullptr) {
        return kInvalidArgument;
    }
    std::u16string text{};
    while (string[text.size()] != u'\0') {
        if (text.size() >= maximum_attribute_bytes / sizeof(TChar)) {
            return kOutOfMemory;
        }
        text.push_back(string[text.size()]);
    }
    return put(id, Value(std::move(text)));
}

// Cut to the room there is, and always ended by a zero.
tresult AttributeList::getString(AttrID id, TChar* string, uint32 bytes) noexcept {
    const std::size_t room = bytes / sizeof(TChar);
    if (string == nullptr || room == 0U) {
        return kInvalidArgument;
    }
    const Value* const held = find(id);
    const std::u16string* const text = held == nullptr ? nullptr : std::get_if<std::u16string>(held);
    if (text == nullptr) {
        return kResultFalse;
    }
    const std::size_t count = std::min((*text).size(), room - 1U);
    std::copy_n((*text).data(), count, string);
    string[count] = u'\0';
    return kResultOk;
}

tresult AttributeList::setBinary(AttrID id, const void* data, uint32 bytes) noexcept {
    if (data == nullptr && bytes > 0U) {
        return kInvalidArgument;
    }
    if (bytes > maximum_attribute_bytes) {
        return kOutOfMemory;
    }
    std::vector<char> copy(bytes);
    if (bytes > 0U) {
        std::memcpy(copy.data(), data, bytes);
    }
    return put(id, Value(std::move(copy)));
}

// The answer is borrowed from this list until the attribute is set again.
tresult AttributeList::getBinary(AttrID id, const void*& data, uint32& bytes) noexcept {
    const Value* const held = find(id);
    const std::vector<char>* const kept = held == nullptr ? nullptr : std::get_if<std::vector<char>>(held);
    if (kept == nullptr) {
        data = nullptr;
        bytes = 0U;
        return kResultFalse;
    }
    data = (*kept).data();
    bytes = static_cast<uint32>((*kept).size());
    return kResultOk;
}

// -- messages -----------------------------------------------------------------------------

tresult Message::queryInterface(const TUID id, void** object) noexcept {
    const tresult answered = answer<Steinberg::Vst::IMessage>(*this, Steinberg::Vst::IMessage_iid, id, object);
    return answered;
}

uint32 Message::addRef() noexcept { return count_up(references_); }

uint32 Message::release() noexcept {
    const uint32 left = count_down(references_);
    if (left == 0U) {
        delete this;
    }
    return left;
}

void Message::setMessageID(Steinberg::FIDString id) noexcept {
    name_ = id == nullptr ? std::string{} : std::string(id);
}

// -- the stream ---------------------------------------------------------------------------

tresult MemoryStream::queryInterface(const TUID id, void** object) noexcept {
    const tresult answered = answer<Steinberg::IBStream>(*this, Steinberg::IBStream_iid, id, object);
    return answered;
}

uint32 MemoryStream::addRef() noexcept { return count_up(references_); }

uint32 MemoryStream::release() noexcept {
    const uint32 left = count_down(references_);
    if (left == 0U) {
        delete this;
    }
    return left;
}

tresult MemoryStream::read(void* buffer, int32 bytes, int32* done) noexcept {
    if (done != nullptr) {
        *done = 0;
    }
    if (bytes < 0 || (buffer == nullptr && bytes > 0)) {
        return kInvalidArgument;
    }
    const std::size_t count = std::min(static_cast<std::size_t>(bytes), bytes_.size() - place_);
    if (count > 0U) {
        std::memcpy(buffer, bytes_.data() + place_, count);
        place_ += count;
    }
    if (done != nullptr) {
        *done = static_cast<int32>(count);
    }
    return kResultOk;
}

tresult MemoryStream::write(void* buffer, int32 bytes, int32* done) noexcept {
    if (done != nullptr) {
        *done = 0;
    }
    if (bytes < 0 || (buffer == nullptr && bytes > 0)) {
        return kInvalidArgument;
    }
    const std::size_t count = static_cast<std::size_t>(bytes);
    if (count > maximum_stream_bytes - place_) {
        return kOutOfMemory;
    }
    if (count > 0U) {
        bytes_.resize(std::max(bytes_.size(), place_ + count));
        std::memcpy(bytes_.data() + place_, buffer, count);
        place_ += count;
    }
    if (done != nullptr) {
        *done = bytes;
    }
    return kResultOk;
}

tresult MemoryStream::seek(int64 position, int32 mode, int64* result) noexcept {
    int64 from = 0;
    switch (mode) {
    case kIBSeekSet: break;
    case kIBSeekCur: from = static_cast<int64>(place_); break;
    case kIBSeekEnd: from = static_cast<int64>(bytes_.size()); break;
    default: return kInvalidArgument;
    }
    const int64 size = static_cast<int64>(bytes_.size());
    if (position < -from || position > size - from) {
        return kResultFalse;
    }
    place_ = static_cast<std::size_t>(from + position);
    if (result != nullptr) {
        *result = from + position;
    }
    return kResultOk;
}

tresult MemoryStream::tell(int64* position) noexcept {
    if (position == nullptr) {
        return kInvalidArgument;
    }
    *position = static_cast<int64>(place_);
    return kResultOk;
}

} // namespace gui_forms::gui_host::vst3
