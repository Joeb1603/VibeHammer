#pragma once

// M146 (D-148): a value shared between copies of the state and compared by value. The bot's simulator copies
// GameState constantly; the army rules' records, inventory and attachments never change during a game, so every copy
// shares one immutable value (copying is a reference count). Empty is "absent" (army rules off), as std::optional's.
// Equality compares the values (the same pointee is equal at once), so two states are equal exactly as before.

#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>

namespace wh40k::core {

template <typename T>
class Shared {
public:
    Shared() = default;
    Shared(std::nullopt_t) {}                                                    // NOLINT: as std::optional
    Shared(T value) : value_(std::make_shared<const T>(std::move(value))) {}     // NOLINT: as std::optional
    Shared& operator=(std::nullopt_t) {
        value_.reset();
        return *this;
    }
    Shared& operator=(T value) {
        value_ = std::make_shared<const T>(std::move(value));
        return *this;
    }

    [[nodiscard]] bool has_value() const noexcept { return value_ != nullptr; }
    explicit operator bool() const noexcept { return has_value(); }
    [[nodiscard]] const T& operator*() const { return value(); }
    [[nodiscard]] const T* operator->() const { return &value(); }
    [[nodiscard]] const T& value() const {
        if (!value_) throw std::logic_error("D-148: an empty Shared value was read");
        return *value_;
    }
    void reset() noexcept { value_.reset(); }

    friend bool operator==(const Shared& a, const Shared& b) {
        if (a.value_ == b.value_) return true;
        if (!a.value_ || !b.value_) return false;
        return *a.value_ == *b.value_;
    }

private:
    std::shared_ptr<const T> value_;
};

}  // namespace wh40k::core
