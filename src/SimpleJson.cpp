#include "SimpleJson.h"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace chromalite::json {

Value::Value() noexcept : storage_(nullptr) {}

Value::Value(std::nullptr_t) noexcept : storage_(nullptr) {}

Value::Value(bool value) noexcept : storage_(value) {}

Value::Value(float value) noexcept : storage_(static_cast<double>(value)) {}

Value::Value(double value) noexcept : storage_(value) {}

Value::Value(const char* value) : storage_(std::string(value != nullptr ? value : "")) {}

Value::Value(std::string value) : storage_(std::move(value)) {}

Value::Value(std::string_view value) : storage_(std::string(value)) {}

Value::Value(Array value) : storage_(std::move(value)) {}

Value::Value(Object value) : storage_(std::move(value)) {}

ValueType Value::GetType() const noexcept {
    return static_cast<ValueType>(storage_.index());
}

bool Value::IsNull() const noexcept {
    return std::holds_alternative<std::nullptr_t>(storage_);
}

bool Value::IsBoolean() const noexcept {
    return std::holds_alternative<bool>(storage_);
}

bool Value::IsNumber() const noexcept {
    return std::holds_alternative<double>(storage_);
}

bool Value::IsString() const noexcept {
    return std::holds_alternative<std::string>(storage_);
}

bool Value::IsArray() const noexcept {
    return std::holds_alternative<Array>(storage_);
}

bool Value::IsObject() const noexcept {
    return std::holds_alternative<Object>(storage_);
}

bool& Value::AsBoolean() {
    return std::get<bool>(storage_);
}

const bool& Value::AsBoolean() const {
    return std::get<bool>(storage_);
}

double& Value::AsNumber() {
    return std::get<double>(storage_);
}

const double& Value::AsNumber() const {
    return std::get<double>(storage_);
}

std::string& Value::AsString() {
    return std::get<std::string>(storage_);
}

const std::string& Value::AsString() const {
    return std::get<std::string>(storage_);
}

Value::Array& Value::AsArray() {
    return std::get<Array>(storage_);
}

const Value::Array& Value::AsArray() const {
    return std::get<Array>(storage_);
}

Value::Object& Value::AsObject() {
    return std::get<Object>(storage_);
}

const Value::Object& Value::AsObject() const {
    return std::get<Object>(storage_);
}

Value* Value::Find(std::string_view key) noexcept {
    if (!IsObject()) {
        return nullptr;
    }
    auto& object = std::get<Object>(storage_);
    const auto found = object.find(key);
    return found != object.end() ? &found->second : nullptr;
}

const Value* Value::Find(std::string_view key) const noexcept {
    if (!IsObject()) {
        return nullptr;
    }
    const auto& object = std::get<Object>(storage_);
    const auto found = object.find(key);
    return found != object.end() ? &found->second : nullptr;
}

Value& Value::At(std::size_t index) {
    return AsArray().at(index);
}

const Value& Value::At(std::size_t index) const {
    return AsArray().at(index);
}

Value& Value::At(std::string_view key) {
    auto& object = AsObject();
    const auto found = object.find(key);
    if (found == object.end()) {
        throw std::out_of_range("JSON object key not found");
    }
    return found->second;
}

const Value& Value::At(std::string_view key) const {
    const auto& object = AsObject();
    const auto found = object.find(key);
    if (found == object.end()) {
        throw std::out_of_range("JSON object key not found");
    }
    return found->second;
}

Value& Value::operator[](std::size_t index) {
    return AsArray()[index];
}

const Value& Value::operator[](std::size_t index) const {
    return AsArray()[index];
}

Value& Value::operator[](std::string key) {
    return AsObject()[std::move(key)];
}

namespace {

constexpr std::size_t kMaximumNesting = 256;

struct Utf8Sequence {
    bool valid = false;
    std::size_t length = 0;
    std::size_t errorOffset = 0;
};

[[nodiscard]] bool IsContinuation(unsigned char value) {
    return value >= 0x80U && value <= 0xBFU;
}

[[nodiscard]] Utf8Sequence InspectUtf8(std::string_view text, std::size_t offset) {
    Utf8Sequence result{false, 0, offset};
    if (offset >= text.size()) {
        return result;
    }

    const auto first = static_cast<unsigned char>(text[offset]);
    if (first <= 0x7FU) {
        return {true, 1, offset};
    }

    std::size_t length = 0;
    if (first >= 0xC2U && first <= 0xDFU) {
        length = 2;
    } else if (first >= 0xE0U && first <= 0xEFU) {
        length = 3;
    } else if (first >= 0xF0U && first <= 0xF4U) {
        length = 4;
    } else {
        return result;
    }

    const std::size_t available = text.size() - offset;
    for (std::size_t index = 1; index < length && index < available; ++index) {
        if (!IsContinuation(static_cast<unsigned char>(text[offset + index]))) {
            result.errorOffset = offset + index;
            return result;
        }
    }

    if (available >= 2) {
        const auto second = static_cast<unsigned char>(text[offset + 1]);
        if ((first == 0xE0U && second < 0xA0U) ||
            (first == 0xEDU && second > 0x9FU) ||
            (first == 0xF0U && second < 0x90U) ||
            (first == 0xF4U && second > 0x8FU)) {
            result.errorOffset = offset + 1;
            return result;
        }
    }
    if (available < length) {
        result.errorOffset = text.size();
        return result;
    }

    return {true, length, offset};
}

void AppendCodePoint(std::string& output, std::uint32_t codePoint) {
    if (codePoint <= 0x7FU) {
        output.push_back(static_cast<char>(codePoint));
    } else if (codePoint <= 0x7FFU) {
        output.push_back(static_cast<char>(0xC0U | (codePoint >> 6U)));
        output.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
    } else if (codePoint <= 0xFFFFU) {
        output.push_back(static_cast<char>(0xE0U | (codePoint >> 12U)));
        output.push_back(static_cast<char>(0x80U | ((codePoint >> 6U) & 0x3FU)));
        output.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
    } else {
        output.push_back(static_cast<char>(0xF0U | (codePoint >> 18U)));
        output.push_back(static_cast<char>(0x80U | ((codePoint >> 12U) & 0x3FU)));
        output.push_back(static_cast<char>(0x80U | ((codePoint >> 6U) & 0x3FU)));
        output.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
    }
}

class Parser {
public:
    explicit Parser(std::string_view input) : input_(input) {}

    [[nodiscard]] ParseResult Run() {
        if (input_.size() >= 3 &&
            static_cast<unsigned char>(input_[0]) == 0xEFU &&
            static_cast<unsigned char>(input_[1]) == 0xBBU &&
            static_cast<unsigned char>(input_[2]) == 0xBFU) {
            position_ = 3;
            contentStart_ = 3;
        }

        SkipWhitespace();
        Value value;
        if (!ParseValue(value, 0)) {
            return FailureResult();
        }
        SkipWhitespace();
        if (position_ != input_.size()) {
            SetError(position_, "unexpected characters after the JSON value");
            return FailureResult();
        }
        return ParseResult{std::move(value), std::nullopt};
    }

private:
    void SkipWhitespace() {
        while (position_ < input_.size()) {
            const char current = input_[position_];
            if (current != ' ' && current != '\t' && current != '\r' && current != '\n') {
                return;
            }
            ++position_;
        }
    }

    [[nodiscard]] bool ParseValue(Value& output, std::size_t depth) {
        if (position_ >= input_.size()) {
            SetError(position_, "expected a JSON value");
            return false;
        }

        switch (input_[position_]) {
        case 'n':
            if (!ParseLiteral("null")) {
                return false;
            }
            output = nullptr;
            return true;
        case 't':
            if (!ParseLiteral("true")) {
                return false;
            }
            output = true;
            return true;
        case 'f':
            if (!ParseLiteral("false")) {
                return false;
            }
            output = false;
            return true;
        case '"': {
            std::string stringValue;
            if (!ParseString(stringValue)) {
                return false;
            }
            output = Value(std::move(stringValue));
            return true;
        }
        case '[':
            return ParseArray(output, depth);
        case '{':
            return ParseObject(output, depth);
        default:
            if (input_[position_] == '-' ||
                (input_[position_] >= '0' && input_[position_] <= '9')) {
                return ParseNumber(output);
            }
            SetError(position_, "expected a JSON value");
            return false;
        }
    }

    [[nodiscard]] bool ParseLiteral(std::string_view literal) {
        for (std::size_t index = 0; index < literal.size(); ++index) {
            if (index >= input_.size() - position_) {
                SetError(input_.size(), "incomplete JSON literal; expected '" +
                    std::string(literal) + "'");
                return false;
            }
            if (input_[position_ + index] != literal[index]) {
                SetError(position_ + index, "invalid JSON literal; expected '" +
                    std::string(literal) + "'");
                return false;
            }
        }
        position_ += literal.size();
        return true;
    }

    [[nodiscard]] bool ParseArray(Value& output, std::size_t depth) {
        if (depth >= kMaximumNesting) {
            SetError(position_, "maximum JSON nesting depth exceeded");
            return false;
        }

        ++position_; // '['
        SkipWhitespace();
        Value::Array array;
        if (position_ < input_.size() && input_[position_] == ']') {
            ++position_;
            output = Value(std::move(array));
            return true;
        }

        while (true) {
            Value element;
            if (!ParseValue(element, depth + 1)) {
                return false;
            }
            array.push_back(std::move(element));
            SkipWhitespace();
            if (position_ >= input_.size()) {
                SetError(position_, "expected ',' or ']' in array");
                return false;
            }
            if (input_[position_] == ']') {
                ++position_;
                output = Value(std::move(array));
                return true;
            }
            if (input_[position_] != ',') {
                SetError(position_, "expected ',' or ']' in array");
                return false;
            }
            ++position_;
            SkipWhitespace();
        }
    }

    [[nodiscard]] bool ParseObject(Value& output, std::size_t depth) {
        if (depth >= kMaximumNesting) {
            SetError(position_, "maximum JSON nesting depth exceeded");
            return false;
        }

        ++position_; // '{'
        SkipWhitespace();
        Value::Object object;
        if (position_ < input_.size() && input_[position_] == '}') {
            ++position_;
            output = Value(std::move(object));
            return true;
        }

        while (true) {
            if (position_ >= input_.size() || input_[position_] != '"') {
                SetError(position_, "expected a string member name");
                return false;
            }
            std::string key;
            if (!ParseString(key)) {
                return false;
            }
            SkipWhitespace();
            if (position_ >= input_.size() || input_[position_] != ':') {
                SetError(position_, "expected ':' after object member name");
                return false;
            }
            ++position_;
            SkipWhitespace();

            Value member;
            if (!ParseValue(member, depth + 1)) {
                return false;
            }
            object.insert_or_assign(std::move(key), std::move(member));

            SkipWhitespace();
            if (position_ >= input_.size()) {
                SetError(position_, "expected ',' or '}' in object");
                return false;
            }
            if (input_[position_] == '}') {
                ++position_;
                output = Value(std::move(object));
                return true;
            }
            if (input_[position_] != ',') {
                SetError(position_, "expected ',' or '}' in object");
                return false;
            }
            ++position_;
            SkipWhitespace();
        }
    }

    [[nodiscard]] bool ParseNumber(Value& output) {
        const std::size_t start = position_;
        if (input_[position_] == '-') {
            ++position_;
            if (position_ >= input_.size()) {
                SetError(position_, "expected a digit after '-'");
                return false;
            }
        }

        if (input_[position_] == '0') {
            ++position_;
            if (position_ < input_.size() && input_[position_] >= '0' && input_[position_] <= '9') {
                SetError(position_, "leading zeroes are not allowed in JSON numbers");
                return false;
            }
        } else if (input_[position_] >= '1' && input_[position_] <= '9') {
            do {
                ++position_;
            } while (position_ < input_.size() &&
                     input_[position_] >= '0' && input_[position_] <= '9');
        } else {
            SetError(position_, "expected a digit in JSON number");
            return false;
        }

        if (position_ < input_.size() && input_[position_] == '.') {
            ++position_;
            if (position_ >= input_.size() || input_[position_] < '0' || input_[position_] > '9') {
                SetError(position_, "expected a digit after the decimal point");
                return false;
            }
            do {
                ++position_;
            } while (position_ < input_.size() &&
                     input_[position_] >= '0' && input_[position_] <= '9');
        }

        if (position_ < input_.size() && (input_[position_] == 'e' || input_[position_] == 'E')) {
            ++position_;
            if (position_ < input_.size() && (input_[position_] == '+' || input_[position_] == '-')) {
                ++position_;
            }
            if (position_ >= input_.size() || input_[position_] < '0' || input_[position_] > '9') {
                SetError(position_, "expected a digit in the number exponent");
                return false;
            }
            do {
                ++position_;
            } while (position_ < input_.size() &&
                     input_[position_] >= '0' && input_[position_] <= '9');
        }

        double number = 0.0;
        const char* begin = input_.data() + start;
        const char* end = input_.data() + position_;
        const auto converted = std::from_chars(begin, end, number, std::chars_format::general);
        if (converted.ec == std::errc::result_out_of_range) {
            SetError(start, "JSON number is outside the supported range");
            return false;
        }
        if (converted.ec != std::errc{} || converted.ptr != end) {
            SetError(start, "invalid JSON number");
            return false;
        }

        output = number;
        return true;
    }

    [[nodiscard]] bool ParseString(std::string& output) {
        ++position_; // opening quote
        output.clear();

        while (position_ < input_.size()) {
            const auto current = static_cast<unsigned char>(input_[position_]);
            if (current == static_cast<unsigned char>('"')) {
                ++position_;
                return true;
            }
            if (current == static_cast<unsigned char>('\\')) {
                if (!ParseEscape(output)) {
                    return false;
                }
                continue;
            }
            if (current < 0x20U) {
                SetError(position_, "unescaped control character in string");
                return false;
            }
            if (current <= 0x7FU) {
                output.push_back(static_cast<char>(current));
                ++position_;
                continue;
            }

            const Utf8Sequence sequence = InspectUtf8(input_, position_);
            if (!sequence.valid) {
                SetError(sequence.errorOffset, "invalid UTF-8 sequence in string");
                return false;
            }
            output.append(input_.substr(position_, sequence.length));
            position_ += sequence.length;
        }

        SetError(position_, "unterminated string");
        return false;
    }

    [[nodiscard]] bool ParseEscape(std::string& output) {
        ++position_; // backslash
        if (position_ >= input_.size()) {
            SetError(position_, "unterminated escape sequence");
            return false;
        }

        const char escape = input_[position_++];
        switch (escape) {
        case '"':
        case '\\':
        case '/':
            output.push_back(escape);
            return true;
        case 'b':
            output.push_back('\b');
            return true;
        case 'f':
            output.push_back('\f');
            return true;
        case 'n':
            output.push_back('\n');
            return true;
        case 'r':
            output.push_back('\r');
            return true;
        case 't':
            output.push_back('\t');
            return true;
        case 'u':
            return ParseUnicodeEscape(output);
        default:
            SetError(position_ - 1, "invalid string escape sequence");
            return false;
        }
    }

    [[nodiscard]] bool ParseUnicodeEscape(std::string& output) {
        std::uint16_t first = 0;
        if (!ParseHexQuad(first)) {
            return false;
        }

        std::uint32_t codePoint = first;
        if (first >= 0xD800U && first <= 0xDBFFU) {
            if (position_ + 2 > input_.size() ||
                input_[position_] != '\\' || input_[position_ + 1] != 'u') {
                SetError(position_, "high surrogate must be followed by a low surrogate");
                return false;
            }
            position_ += 2;
            std::uint16_t second = 0;
            if (!ParseHexQuad(second)) {
                return false;
            }
            if (second < 0xDC00U || second > 0xDFFFU) {
                SetError(position_ - 4, "invalid low surrogate");
                return false;
            }
            codePoint = 0x10000U +
                ((static_cast<std::uint32_t>(first) - 0xD800U) << 10U) +
                (static_cast<std::uint32_t>(second) - 0xDC00U);
        } else if (first >= 0xDC00U && first <= 0xDFFFU) {
            SetError(position_ - 4, "unexpected low surrogate");
            return false;
        }

        AppendCodePoint(output, codePoint);
        return true;
    }

    [[nodiscard]] bool ParseHexQuad(std::uint16_t& output) {
        if (input_.size() - position_ < 4) {
            SetError(input_.size(), "incomplete Unicode escape sequence");
            return false;
        }

        std::uint16_t value = 0;
        for (std::size_t index = 0; index < 4; ++index) {
            const char digit = input_[position_ + index];
            unsigned int nibble = 0;
            if (digit >= '0' && digit <= '9') {
                nibble = static_cast<unsigned int>(digit - '0');
            } else if (digit >= 'a' && digit <= 'f') {
                nibble = static_cast<unsigned int>(digit - 'a') + 10U;
            } else if (digit >= 'A' && digit <= 'F') {
                nibble = static_cast<unsigned int>(digit - 'A') + 10U;
            } else {
                SetError(position_ + index, "invalid hexadecimal digit in Unicode escape");
                return false;
            }
            value = static_cast<std::uint16_t>((value << 4U) | nibble);
        }
        position_ += 4;
        output = value;
        return true;
    }

    void SetError(std::size_t offset, std::string message) {
        if (error_.has_value()) {
            return;
        }

        ParseError error;
        error.offset = offset;
        error.message = std::move(message);
        for (std::size_t index = contentStart_;
             index < offset && index < input_.size();
             ++index) {
            const auto current = static_cast<unsigned char>(input_[index]);
            if (current == static_cast<unsigned char>('\r')) {
                ++error.line;
                error.column = 1;
                if (index + 1 < offset && input_[index + 1] == '\n') {
                    ++index;
                }
            } else if (current == static_cast<unsigned char>('\n')) {
                ++error.line;
                error.column = 1;
            } else if (!IsContinuation(current)) {
                ++error.column;
            }
        }
        error_ = std::move(error);
    }

    [[nodiscard]] ParseResult FailureResult() {
        if (!error_.has_value()) {
            SetError(position_, "invalid JSON");
        }
        return ParseResult{std::nullopt, std::move(error_)};
    }

    std::string_view input_;
    std::size_t position_ = 0;
    std::size_t contentStart_ = 0;
    std::optional<ParseError> error_;
};

void AppendIndent(std::string& output, std::size_t depth, unsigned int indentWidth) {
    output.append(depth * static_cast<std::size_t>(indentWidth), ' ');
}

void AppendEscapedString(std::string& output, std::string_view value) {
    static constexpr char kHexDigits[] = "0123456789abcdef";
    output.push_back('"');
    std::size_t position = 0;
    while (position < value.size()) {
        const auto current = static_cast<unsigned char>(value[position]);
        switch (current) {
        case '"':
            output.append("\\\"");
            ++position;
            break;
        case '\\':
            output.append("\\\\");
            ++position;
            break;
        case '\b':
            output.append("\\b");
            ++position;
            break;
        case '\f':
            output.append("\\f");
            ++position;
            break;
        case '\n':
            output.append("\\n");
            ++position;
            break;
        case '\r':
            output.append("\\r");
            ++position;
            break;
        case '\t':
            output.append("\\t");
            ++position;
            break;
        default:
            if (current < 0x20U) {
                output.append("\\u00");
                output.push_back(kHexDigits[(current >> 4U) & 0x0FU]);
                output.push_back(kHexDigits[current & 0x0FU]);
                ++position;
            } else if (current <= 0x7FU) {
                output.push_back(static_cast<char>(current));
                ++position;
            } else {
                const Utf8Sequence sequence = InspectUtf8(value, position);
                if (!sequence.valid) {
                    throw std::invalid_argument("cannot serialize a string containing invalid UTF-8");
                }
                output.append(value.substr(position, sequence.length));
                position += sequence.length;
            }
            break;
        }
    }
    output.push_back('"');
}

void AppendValue(
    std::string& output,
    const Value& value,
    bool pretty,
    unsigned int indentWidth,
    std::size_t depth) {
    switch (value.GetType()) {
    case ValueType::Null:
        output.append("null");
        break;
    case ValueType::Boolean:
        output.append(value.AsBoolean() ? "true" : "false");
        break;
    case ValueType::Number: {
        const double number = value.AsNumber();
        if (!std::isfinite(number)) {
            throw std::invalid_argument("cannot serialize a non-finite JSON number");
        }
        char buffer[64]{};
        const auto converted = std::to_chars(
            std::begin(buffer),
            std::end(buffer),
            number,
            std::chars_format::general);
        if (converted.ec != std::errc{}) {
            throw std::runtime_error("failed to serialize JSON number");
        }
        output.append(buffer, converted.ptr);
        break;
    }
    case ValueType::String:
        AppendEscapedString(output, value.AsString());
        break;
    case ValueType::Array: {
        const auto& array = value.AsArray();
        output.push_back('[');
        if (!array.empty()) {
            if (pretty) {
                output.push_back('\n');
            }
            for (std::size_t index = 0; index < array.size(); ++index) {
                if (pretty) {
                    AppendIndent(output, depth + 1, indentWidth);
                }
                AppendValue(output, array[index], pretty, indentWidth, depth + 1);
                if (index + 1 < array.size()) {
                    output.push_back(',');
                }
                if (pretty) {
                    output.push_back('\n');
                }
            }
            if (pretty) {
                AppendIndent(output, depth, indentWidth);
            }
        }
        output.push_back(']');
        break;
    }
    case ValueType::Object: {
        const auto& object = value.AsObject();
        output.push_back('{');
        if (!object.empty()) {
            if (pretty) {
                output.push_back('\n');
            }
            std::size_t index = 0;
            for (const auto& [key, member] : object) {
                if (pretty) {
                    AppendIndent(output, depth + 1, indentWidth);
                }
                AppendEscapedString(output, key);
                output.append(pretty ? ": " : ":");
                AppendValue(output, member, pretty, indentWidth, depth + 1);
                if (++index < object.size()) {
                    output.push_back(',');
                }
                if (pretty) {
                    output.push_back('\n');
                }
            }
            if (pretty) {
                AppendIndent(output, depth, indentWidth);
            }
        }
        output.push_back('}');
        break;
    }
    }
}

} // namespace

ParseResult Parse(std::string_view utf8) {
    return Parser(utf8).Run();
}

std::string Stringify(const Value& value, bool pretty, unsigned int indentWidth) {
    std::string output;
    AppendValue(output, value, pretty, indentWidth, 0);
    return output;
}

} // namespace chromalite::json
