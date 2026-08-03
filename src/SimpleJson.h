#pragma once

#include <concepts>
#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

namespace chromalite::json {

enum class ValueType {
    Null,
    Boolean,
    Number,
    String,
    Array,
    Object,
};

// A small owning JSON DOM. JSON numbers are represented as IEEE-754 doubles.
class Value {
public:
    using Array = std::vector<Value>;
    using Object = std::map<std::string, Value, std::less<>>;

    Value() noexcept;
    Value(std::nullptr_t) noexcept;
    Value(bool value) noexcept;
    Value(float value) noexcept;
    Value(double value) noexcept;

    template <typename Integer>
        requires(std::integral<std::remove_cvref_t<Integer>> &&
                 !std::same_as<std::remove_cvref_t<Integer>, bool>)
    Value(Integer value) noexcept : storage_(static_cast<double>(value)) {}

    Value(const char* value);
    Value(std::string value);
    Value(std::string_view value);
    Value(Array value);
    Value(Object value);

    [[nodiscard]] ValueType GetType() const noexcept;
    [[nodiscard]] bool IsNull() const noexcept;
    [[nodiscard]] bool IsBoolean() const noexcept;
    [[nodiscard]] bool IsNumber() const noexcept;
    [[nodiscard]] bool IsString() const noexcept;
    [[nodiscard]] bool IsArray() const noexcept;
    [[nodiscard]] bool IsObject() const noexcept;

    [[nodiscard]] bool& AsBoolean();
    [[nodiscard]] const bool& AsBoolean() const;
    [[nodiscard]] double& AsNumber();
    [[nodiscard]] const double& AsNumber() const;
    [[nodiscard]] std::string& AsString();
    [[nodiscard]] const std::string& AsString() const;
    [[nodiscard]] Array& AsArray();
    [[nodiscard]] const Array& AsArray() const;
    [[nodiscard]] Object& AsObject();
    [[nodiscard]] const Object& AsObject() const;

    // Object lookup returns nullptr when this value is not an object or the key
    // does not exist.
    [[nodiscard]] Value* Find(std::string_view key) noexcept;
    [[nodiscard]] const Value* Find(std::string_view key) const noexcept;

    // At() and operator[] follow the standard container conventions. The
    // string operator[] creates an object member and requires an object value.
    [[nodiscard]] Value& At(std::size_t index);
    [[nodiscard]] const Value& At(std::size_t index) const;
    [[nodiscard]] Value& At(std::string_view key);
    [[nodiscard]] const Value& At(std::string_view key) const;
    [[nodiscard]] Value& operator[](std::size_t index);
    [[nodiscard]] const Value& operator[](std::size_t index) const;
    [[nodiscard]] Value& operator[](std::string key);

private:
    using Storage = std::variant<std::nullptr_t, bool, double, std::string, Array, Object>;
    Storage storage_;
};

struct ParseError {
    // Byte offset into the original UTF-8 input. line and column are one-based.
    std::size_t offset = 0;
    std::size_t line = 1;
    std::size_t column = 1;
    std::string message;
};

struct ParseResult {
    std::optional<Value> value;
    std::optional<ParseError> error;

    [[nodiscard]] bool Ok() const noexcept { return value.has_value(); }
    [[nodiscard]] explicit operator bool() const noexcept { return Ok(); }
};

// Parses one complete JSON value. An optional UTF-8 BOM is accepted. Raw UTF-8
// and escaped UTF-16 surrogate pairs are validated.
[[nodiscard]] ParseResult Parse(std::string_view utf8);

// Produces UTF-8 JSON. Invalid UTF-8 strings and non-finite numbers throw
// std::invalid_argument. indentWidth is used only when pretty is true.
[[nodiscard]] std::string Stringify(
    const Value& value,
    bool pretty = false,
    unsigned int indentWidth = 2);

} // namespace chromalite::json
