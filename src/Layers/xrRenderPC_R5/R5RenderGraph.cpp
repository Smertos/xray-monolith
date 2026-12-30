#include "R5RenderGraph.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace xray::render::r5
{
namespace
{
constexpr std::size_t MaxJsonBytes = 4U * 1024U * 1024U;
constexpr std::size_t MaxJsonDepth = 64U;
constexpr std::size_t MaxJsonValues = 100000U;
constexpr std::size_t NoProducer = std::numeric_limits<std::size_t>::max();

struct JsonNumber
{
    std::string text;
};

struct JsonValue
{
    using Array = std::vector<JsonValue>;
    using Object = std::vector<std::pair<std::string, JsonValue>>;
    using Storage = std::variant<std::nullptr_t, bool, JsonNumber, std::string, Array, Object>;

    Storage storage = nullptr;
};

class JsonParser
{
  public:
    JsonParser(std::string_view input, std::string_view path) : input_(input), path_(path)
    {
    }

    bool parse(JsonValue& value, std::string& diagnostics)
    {
        diagnostics_ = &diagnostics;
        diagnostics.clear();
        if (input_.size() > MaxJsonBytes)
            return fail("JSON document exceeds the 4 MiB limit");
        skip_whitespace();
        if (!parse_value(value, 0U))
            return false;
        skip_whitespace();
        if (position_ != input_.size())
            return fail("unexpected trailing JSON data");
        return true;
    }

  private:
    bool parse_value(JsonValue& value, std::size_t depth)
    {
        if (++value_count_ > MaxJsonValues)
            return fail("JSON value limit exceeded");
        if (position_ >= input_.size())
            return fail("unexpected end of JSON input");

        const char current = input_[position_];
        if (current == '{')
            return parse_object(value, depth);
        if (current == '[')
            return parse_array(value, depth);
        if (current == '"')
        {
            std::string text;
            if (!parse_string(text))
                return false;
            value.storage = std::move(text);
            return true;
        }
        if (current == 't')
            return parse_literal("true", true, value);
        if (current == 'f')
            return parse_literal("false", false, value);
        if (current == 'n')
        {
            if (input_.substr(position_, 4U) != "null")
                return fail("invalid JSON literal");
            position_ += 4U;
            value.storage = nullptr;
            return true;
        }
        if (current == '-' || (current >= '0' && current <= '9'))
            return parse_number(value);
        return fail("unexpected JSON token");
    }

    bool parse_object(JsonValue& value, std::size_t depth)
    {
        if (depth >= MaxJsonDepth)
            return fail("JSON nesting depth limit exceeded");
        ++position_;
        skip_whitespace();
        JsonValue::Object object;
        if (consume('}'))
        {
            value.storage = std::move(object);
            return true;
        }

        while (true)
        {
            if (position_ >= input_.size() || input_[position_] != '"')
                return fail("JSON object key must be a string");
            std::string key;
            if (!parse_string(key))
                return false;
            if (std::any_of(object.begin(), object.end(),
                            [&key](const auto& member) { return member.first == key; }))
            {
                return fail("duplicate JSON object key '" + key + "'");
            }
            skip_whitespace();
            if (!consume(':'))
                return fail("expected ':' after JSON object key");
            skip_whitespace();
            JsonValue member;
            if (!parse_value(member, depth + 1U))
                return false;
            object.emplace_back(std::move(key), std::move(member));
            skip_whitespace();
            if (consume('}'))
                break;
            if (!consume(','))
                return fail("expected ',' or '}' in JSON object");
            skip_whitespace();
        }
        value.storage = std::move(object);
        return true;
    }

    bool parse_array(JsonValue& value, std::size_t depth)
    {
        if (depth >= MaxJsonDepth)
            return fail("JSON nesting depth limit exceeded");
        ++position_;
        skip_whitespace();
        JsonValue::Array array;
        if (consume(']'))
        {
            value.storage = std::move(array);
            return true;
        }
        while (true)
        {
            JsonValue element;
            if (!parse_value(element, depth + 1U))
                return false;
            array.push_back(std::move(element));
            skip_whitespace();
            if (consume(']'))
                break;
            if (!consume(','))
                return fail("expected ',' or ']' in JSON array");
            skip_whitespace();
        }
        value.storage = std::move(array);
        return true;
    }

    bool parse_string(std::string& text)
    {
        if (!consume('"'))
            return fail("expected JSON string");
        text.clear();
        while (position_ < input_.size())
        {
            const unsigned char current = static_cast<unsigned char>(input_[position_++]);
            if (current == '"')
                return true;
            if (current < 0x20U)
                return fail("unescaped control character in JSON string");
            if (current != '\\')
            {
                text.push_back(static_cast<char>(current));
                continue;
            }
            if (position_ >= input_.size())
                return fail("unterminated JSON escape sequence");
            const char escape = input_[position_++];
            switch (escape)
            {
            case '"':
            case '\\':
            case '/':
                text.push_back(escape);
                break;
            case 'b':
                text.push_back('\b');
                break;
            case 'f':
                text.push_back('\f');
                break;
            case 'n':
                text.push_back('\n');
                break;
            case 'r':
                text.push_back('\r');
                break;
            case 't':
                text.push_back('\t');
                break;
            case 'u':
                if (!parse_unicode_escape(text))
                    return false;
                break;
            default:
                return fail("invalid JSON escape sequence");
            }
        }
        return fail("unterminated JSON string");
    }

    bool parse_unicode_escape(std::string& text)
    {
        std::uint32_t codepoint = 0U;
        if (!parse_hex_quad(codepoint))
            return false;
        if (codepoint >= 0xD800U && codepoint <= 0xDBFFU)
        {
            if (position_ + 2U > input_.size() || input_[position_] != '\\' ||
                input_[position_ + 1U] != 'u')
            {
                return fail("high surrogate is missing its low surrogate");
            }
            position_ += 2U;
            std::uint32_t low = 0U;
            if (!parse_hex_quad(low))
                return false;
            if (low < 0xDC00U || low > 0xDFFFU)
                return fail("invalid low surrogate in JSON string");
            codepoint = 0x10000U + ((codepoint - 0xD800U) << 10U) + (low - 0xDC00U);
        }
        else if (codepoint >= 0xDC00U && codepoint <= 0xDFFFU)
        {
            return fail("unexpected low surrogate in JSON string");
        }
        append_utf8(text, codepoint);
        return true;
    }

    bool parse_hex_quad(std::uint32_t& value)
    {
        if (position_ + 4U > input_.size())
            return fail("truncated Unicode escape in JSON string");
        value = 0U;
        for (std::size_t index = 0; index != 4U; ++index)
        {
            const char digit = input_[position_++];
            value <<= 4U;
            if (digit >= '0' && digit <= '9')
                value |= static_cast<std::uint32_t>(digit - '0');
            else if (digit >= 'a' && digit <= 'f')
                value |= static_cast<std::uint32_t>(digit - 'a' + 10);
            else if (digit >= 'A' && digit <= 'F')
                value |= static_cast<std::uint32_t>(digit - 'A' + 10);
            else
                return fail("invalid Unicode escape in JSON string");
        }
        return true;
    }

    static void append_utf8(std::string& text, std::uint32_t codepoint)
    {
        if (codepoint <= 0x7FU)
            text.push_back(static_cast<char>(codepoint));
        else if (codepoint <= 0x7FFU)
        {
            text.push_back(static_cast<char>(0xC0U | (codepoint >> 6U)));
            text.push_back(static_cast<char>(0x80U | (codepoint & 0x3FU)));
        }
        else if (codepoint <= 0xFFFFU)
        {
            text.push_back(static_cast<char>(0xE0U | (codepoint >> 12U)));
            text.push_back(static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3FU)));
            text.push_back(static_cast<char>(0x80U | (codepoint & 0x3FU)));
        }
        else
        {
            text.push_back(static_cast<char>(0xF0U | (codepoint >> 18U)));
            text.push_back(static_cast<char>(0x80U | ((codepoint >> 12U) & 0x3FU)));
            text.push_back(static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3FU)));
            text.push_back(static_cast<char>(0x80U | (codepoint & 0x3FU)));
        }
    }

    bool parse_number(JsonValue& value)
    {
        const std::size_t begin = position_;
        consume('-');
        if (position_ >= input_.size())
            return fail("truncated JSON number");
        if (input_[position_] == '0')
            ++position_;
        else if (input_[position_] >= '1' && input_[position_] <= '9')
        {
            while (position_ < input_.size() && input_[position_] >= '0' &&
                   input_[position_] <= '9')
            {
                ++position_;
            }
        }
        else
            return fail("invalid JSON number");

        if (consume('.'))
        {
            const std::size_t fraction_begin = position_;
            while (position_ < input_.size() && input_[position_] >= '0' &&
                   input_[position_] <= '9')
            {
                ++position_;
            }
            if (fraction_begin == position_)
                return fail("JSON fraction has no digits");
        }
        if (position_ < input_.size() && (input_[position_] == 'e' || input_[position_] == 'E'))
        {
            ++position_;
            if (position_ < input_.size() && (input_[position_] == '+' || input_[position_] == '-'))
                ++position_;
            const std::size_t exponent_begin = position_;
            while (position_ < input_.size() && input_[position_] >= '0' &&
                   input_[position_] <= '9')
            {
                ++position_;
            }
            if (exponent_begin == position_)
                return fail("JSON exponent has no digits");
        }
        value.storage = JsonNumber{std::string(input_.substr(begin, position_ - begin))};
        return true;
    }

    bool parse_literal(std::string_view literal, bool parsed, JsonValue& value)
    {
        if (input_.substr(position_, literal.size()) != literal)
            return fail("invalid JSON literal");
        position_ += literal.size();
        value.storage = parsed;
        return true;
    }

    void skip_whitespace()
    {
        while (position_ < input_.size())
        {
            const char current = input_[position_];
            if (current != ' ' && current != '\t' && current != '\n' && current != '\r')
                break;
            ++position_;
        }
    }

    bool consume(char expected)
    {
        if (position_ >= input_.size() || input_[position_] != expected)
            return false;
        ++position_;
        return true;
    }

    bool fail(const std::string& message)
    {
        if (diagnostics_ && diagnostics_->empty())
        {
            *diagnostics_ = std::string(path_) + ":" + std::to_string(position_) + ": " + message;
        }
        return false;
    }

    std::string_view input_;
    std::string_view path_;
    std::size_t position_ = 0U;
    std::size_t value_count_ = 0U;
    std::string* diagnostics_ = nullptr;
};

const JsonValue::Object* object(const JsonValue& value)
{
    return std::get_if<JsonValue::Object>(&value.storage);
}

const JsonValue::Array* array(const JsonValue& value)
{
    return std::get_if<JsonValue::Array>(&value.storage);
}

const std::string* string(const JsonValue& value)
{
    return std::get_if<std::string>(&value.storage);
}

const bool* boolean(const JsonValue& value)
{
    return std::get_if<bool>(&value.storage);
}

const JsonValue* member(const JsonValue::Object& value, std::string_view name)
{
    const auto found = std::find_if(value.begin(), value.end(),
                                    [name](const auto& entry) { return entry.first == name; });
    return found == value.end() ? nullptr : &found->second;
}

bool schema_error(std::string& diagnostics, std::string_view path, std::string_view context,
                  std::string_view message)
{
    diagnostics = std::string(path) + ": " + std::string(context) + ": " + std::string(message);
    return false;
}

bool allowed_key(std::string_view key, std::initializer_list<std::string_view> allowed)
{
    return std::find(allowed.begin(), allowed.end(), key) != allowed.end();
}

bool reject_unknown(const JsonValue::Object& value, std::initializer_list<std::string_view> allowed,
                    std::string_view path, std::string_view context, std::string& diagnostics)
{
    for (const auto& entry : value)
    {
        if (!allowed_key(entry.first, allowed))
        {
            return schema_error(diagnostics, path, context, "unknown field '" + entry.first + "'");
        }
    }
    return true;
}

bool required_object(const JsonValue::Object& parent, std::string_view name,
                     const JsonValue::Object*& result, std::string_view path,
                     std::string_view context, std::string& diagnostics)
{
    const JsonValue* value = member(parent, name);
    if (!value || !(result = object(*value)))
        return schema_error(diagnostics, path, context,
                            "field '" + std::string(name) + "' must be an object");
    return true;
}

bool required_string(const JsonValue::Object& parent, std::string_view name, std::string& result,
                     std::string_view path, std::string_view context, std::string& diagnostics)
{
    const JsonValue* value = member(parent, name);
    const std::string* text = value ? string(*value) : nullptr;
    if (!text || text->empty())
        return schema_error(diagnostics, path, context,
                            "field '" + std::string(name) + "' must be a non-empty string");
    result = *text;
    return true;
}

bool optional_string(const JsonValue::Object& parent, std::string_view name, std::string& result,
                     std::string_view path, std::string_view context, std::string& diagnostics)
{
    const JsonValue* value = member(parent, name);
    if (!value)
        return true;
    const std::string* text = string(*value);
    if (!text)
        return schema_error(diagnostics, path, context,
                            "field '" + std::string(name) + "' must be a string");
    result = *text;
    return true;
}

bool optional_bool(const JsonValue::Object& parent, std::string_view name,
                   std::optional<bool>& result, std::string_view path, std::string_view context,
                   std::string& diagnostics)
{
    const JsonValue* value = member(parent, name);
    if (!value)
        return true;
    const bool* parsed = boolean(*value);
    if (!parsed)
        return schema_error(diagnostics, path, context,
                            "field '" + std::string(name) + "' must be a boolean");
    result = *parsed;
    return true;
}

bool string_array(const JsonValue& value, std::vector<std::string>& result, std::string_view path,
                  std::string_view context, std::string& diagnostics)
{
    const JsonValue::Array* values = array(value);
    if (!values)
        return schema_error(diagnostics, path, context, "must be an array of strings");
    result.clear();
    for (const JsonValue& entry : *values)
    {
        const std::string* text = string(entry);
        if (!text || text->empty())
            return schema_error(diagnostics, path, context, "must contain only non-empty strings");
        if (std::find(result.begin(), result.end(), *text) != result.end())
            return schema_error(diagnostics, path, context,
                                "contains duplicate value '" + *text + "'");
        result.push_back(*text);
    }
    return true;
}

bool optional_visibility(const JsonValue::Object& parent, std::vector<std::string>& result,
                         std::string_view path, std::string_view context, std::string& diagnostics)
{
    const JsonValue* value = member(parent, "visibility");
    if (!value)
        return true;
    if (!string_array(*value, result, path, std::string(context) + ".visibility", diagnostics))
        return false;
    for (const std::string& stage : result)
    {
        if (stage != "vertex" && stage != "fragment" && stage != "compute")
            return schema_error(diagnostics, path, context,
                                "visibility contains unsupported stage '" + stage + "'");
    }
    return true;
}

bool parse_uint32(const JsonValue& value, std::uint32_t& result)
{
    const JsonNumber* number = std::get_if<JsonNumber>(&value.storage);
    if (!number || number->text.empty() || number->text.front() == '-' ||
        number->text.find_first_of(".eE") != std::string::npos)
    {
        return false;
    }
    const char* begin = number->text.data();
    const char* end = begin + number->text.size();
    const auto parsed = std::from_chars(begin, end, result);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

bool parse_binding(const JsonValue& value, R5RenderGraphBinding& binding, std::string_view path,
                   std::string_view context, std::string& diagnostics)
{
    const JsonValue::Object* binding_object = object(value);
    if (!binding_object)
        return schema_error(diagnostics, path, context, "binding must be an object");
    if (!reject_unknown(*binding_object, {"class", "count", "visibility", "location", "load", "store"}, path,
                        context, diagnostics) ||
        !required_string(*binding_object, "class", binding.resource_class, path, context,
                         diagnostics) ||
        !optional_visibility(*binding_object, binding.visibility, path, context, diagnostics) ||
        !optional_string(*binding_object, "load", binding.load_operation, path, context,
                         diagnostics) ||
        !optional_string(*binding_object, "store", binding.store_operation, path, context,
                         diagnostics))
    {
        return false;
    }
    if (const JsonValue* count = member(*binding_object, "count"))
    {
        std::uint32_t parsed = 0U;
        if (!parse_uint32(*count, parsed) || parsed == 0U)
            return schema_error(diagnostics, path, context,
                                "binding count must be a positive unsigned integer");
        binding.descriptor_count = parsed;
    }
    if (const JsonValue* location = member(*binding_object, "location"))
    {
        std::uint32_t parsed = 0U;
        if (!parse_uint32(*location, parsed))
            return schema_error(diagnostics, path, context,
                                "binding location must be an unsigned integer");
        binding.location = parsed;
    }
    return true;
}

bool parse_stage(const JsonValue& value, R5RenderGraphProgramStage& stage, std::string_view path,
                 std::string_view context, std::string& diagnostics)
{
    const JsonValue::Object* stage_object = object(value);
    if (!stage_object)
        return schema_error(diagnostics, path, context, "program stage must be an object");
    return reject_unknown(*stage_object, {"source", "entry"}, path, context, diagnostics) &&
           required_string(*stage_object, "source", stage.source, path, context, diagnostics) &&
           required_string(*stage_object, "entry", stage.entry, path, context, diagnostics);
}

bool parse_program(const JsonValue& value, R5RenderGraphProgram& program, std::string_view path,
                   std::string_view context, std::string& diagnostics)
{
    const JsonValue::Object* program_object = object(value);
    if (!program_object)
        return schema_error(diagnostics, path, context, "program must be an object");
    if (!reject_unknown(*program_object, {"vertex", "fragment", "compute"}, path, context,
                        diagnostics))
    {
        return false;
    }
    const auto parse_optional_stage = [&](std::string_view name,
                                          std::optional<R5RenderGraphProgramStage>& result) {
        const JsonValue* stage_value = member(*program_object, name);
        if (!stage_value)
            return true;
        R5RenderGraphProgramStage stage;
        if (!parse_stage(*stage_value, stage, path, std::string(context) + "." + std::string(name),
                         diagnostics))
        {
            return false;
        }
        result = std::move(stage);
        return true;
    };
    return parse_optional_stage("vertex", program.vertex) &&
           parse_optional_stage("fragment", program.fragment) &&
           parse_optional_stage("compute", program.compute);
}

bool parse_work(const JsonValue& value, R5RenderGraphWork& work, std::string_view path,
                std::string_view context, std::string& diagnostics)
{
    const JsonValue::Object* work_object = object(value);
    if (!work_object)
        return schema_error(diagnostics, path, context, "work must be an object");
    if (!reject_unknown(*work_object,
            {"source", "type", "operation", "countSource", "vertexCount",
                "elementCount"}, path, context,
            diagnostics) ||
        !required_string(*work_object, "source", work.source, path, context,
            diagnostics) ||
        !required_string(*work_object, "type", work.type, path, context,
            diagnostics) ||
        !required_string(*work_object, "operation", work.operation, path,
            context, diagnostics) ||
        !optional_string(*work_object, "countSource", work.count_source, path,
            context, diagnostics))
    {
        return false;
    }
    if (const JsonValue* count = member(*work_object, "vertexCount"))
    {
        std::uint32_t parsed = 0U;
        if (!parse_uint32(*count, parsed) || parsed == 0U)
        {
            return schema_error(diagnostics, path, context,
                "vertexCount must be a positive unsigned integer");
        }
        work.vertex_count = parsed;
    }
    if (const JsonValue* count = member(*work_object, "elementCount"))
    {
        std::uint32_t parsed = 0U;
        if (!parse_uint32(*count, parsed) || parsed == 0U)
        {
            return schema_error(diagnostics, path, context,
                "elementCount must be a positive unsigned integer");
        }
        work.element_count = parsed;
    }
    return true;
}

bool parse_inputs(const JsonValue& value, std::vector<R5RenderGraphInput>& inputs,
                  std::string_view path, std::string_view context, std::string& diagnostics)
{
    const JsonValue::Object* inputs_object = object(value);
    if (!inputs_object)
        return schema_error(diagnostics, path, context, "inputs must be an object");
    for (const auto& entry : *inputs_object)
    {
        const JsonValue::Object* input_object = object(entry.second);
        const std::string input_context = std::string(context) + "." + entry.first;
        if (!input_object || !reject_unknown(*input_object, {"source", "type", "access", "binding"},
                                             path, input_context, diagnostics))
        {
            return input_object
                       ? false
                       : schema_error(diagnostics, path, input_context, "input must be an object");
        }
        R5RenderGraphInput input;
        input.name = entry.first;
        input.access = "read";
        if (!required_string(*input_object, "source", input.source, path, input_context,
                             diagnostics) ||
            !required_string(*input_object, "type", input.type, path, input_context, diagnostics) ||
            !optional_string(*input_object, "access", input.access, path, input_context,
                             diagnostics))
        {
            return false;
        }
        if (input.access != "read" && input.access != "write" && input.access != "read_write")
            return schema_error(diagnostics, path, input_context, "unsupported input access");
        if (const JsonValue* binding_value = member(*input_object, "binding"))
        {
            R5RenderGraphBinding binding;
            if (!parse_binding(*binding_value, binding, path, input_context + ".binding",
                               diagnostics))
            {
                return false;
            }
            input.binding = std::move(binding);
        }
        inputs.push_back(std::move(input));
    }
    return true;
}

bool parse_outputs(const JsonValue& value, std::vector<R5RenderGraphOutput>& outputs,
                   std::string_view path, std::string_view context, std::string& diagnostics)
{
    const JsonValue::Object* outputs_object = object(value);
    if (!outputs_object)
        return schema_error(diagnostics, path, context, "outputs must be an object");
    for (const auto& entry : *outputs_object)
    {
        const JsonValue::Object* output_object = object(entry.second);
        const std::string output_context = std::string(context) + "." + entry.first;
        if (!output_object ||
            !reject_unknown(*output_object, {"type", "extent", "lifetime", "binding"}, path,
                            output_context, diagnostics))
        {
            return output_object ? false
                                 : schema_error(diagnostics, path, output_context,
                                                "output must be an object");
        }
        R5RenderGraphOutput output;
        output.name = entry.first;
        output.lifetime = "transient";
        if (!required_string(*output_object, "type", output.type, path, output_context,
                             diagnostics) ||
            !optional_string(*output_object, "extent", output.extent, path, output_context,
                             diagnostics) ||
            !optional_string(*output_object, "lifetime", output.lifetime, path, output_context,
                             diagnostics))
        {
            return false;
        }
        if (output.lifetime != "transient" && output.lifetime != "history" &&
            output.lifetime != "persistent" && output.lifetime != "external")
        {
            return schema_error(diagnostics, path, output_context, "unsupported output lifetime");
        }
        if (const JsonValue* binding_value = member(*output_object, "binding"))
        {
            R5RenderGraphBinding binding;
            if (!parse_binding(*binding_value, binding, path, output_context + ".binding",
                               diagnostics))
            {
                return false;
            }
            output.binding = std::move(binding);
        }
        outputs.push_back(std::move(output));
    }
    return true;
}

bool parse_push_constants(const JsonValue& value, R5RenderGraphPushConstants& push_constants,
                          std::string_view path, std::string_view context, std::string& diagnostics)
{
    const JsonValue::Object* push_object = object(value);
    if (!push_object)
        return schema_error(diagnostics, path, context, "pushConstants must be an object");
    if (!reject_unknown(*push_object, {"type", "visibility", "values"}, path, context,
                        diagnostics) ||
        !required_string(*push_object, "type", push_constants.type, path, context, diagnostics) ||
        !optional_visibility(*push_object, push_constants.visibility, path, context, diagnostics))
    {
        return false;
    }
    const JsonValue::Object* values = nullptr;
    if (!required_object(*push_object, "values", values, path, context, diagnostics))
        return false;
    for (const auto& entry : *values)
    {
        const JsonValue::Object* value_object = object(entry.second);
        const std::string value_context = std::string(context) + ".values." + entry.first;
        if (!value_object ||
            !reject_unknown(*value_object, {"source", "type"}, path, value_context, diagnostics))
        {
            return value_object ? false
                                : schema_error(diagnostics, path, value_context,
                                               "push-constant value must be an object");
        }
        R5RenderGraphPushConstantValue parsed;
        parsed.name = entry.first;
        if (!required_string(*value_object, "source", parsed.source, path, value_context,
                             diagnostics) ||
            !required_string(*value_object, "type", parsed.type, path, value_context, diagnostics))
        {
            return false;
        }
        push_constants.values.push_back(std::move(parsed));
    }
    return true;
}

bool parse_pipeline(const JsonValue& value, R5RenderGraphPipeline& pipeline, std::string_view path,
                    std::string_view context, std::string& diagnostics)
{
    const JsonValue::Object* pipeline_object = object(value);
    if (!pipeline_object)
        return schema_error(diagnostics, path, context, "pipeline must be an object");
    return reject_unknown(*pipeline_object,
                          {"topology", "cull", "frontFace", "depthTest", "depthWrite", "blend", "blendMode"}, path, context,
                          diagnostics) &&
           optional_string(*pipeline_object, "topology", pipeline.topology, path, context,
                           diagnostics) &&
           optional_string(*pipeline_object, "cull", pipeline.cull, path, context, diagnostics) &&
           optional_string(*pipeline_object, "frontFace", pipeline.front_face, path, context,
                           diagnostics) &&
           optional_string(*pipeline_object, "depthTest", pipeline.depth_test, path, context,
                           diagnostics) &&
           optional_bool(*pipeline_object, "depthWrite", pipeline.depth_write, path, context,
                         diagnostics) &&
           optional_bool(*pipeline_object, "blend", pipeline.blend, path, context, diagnostics) &&
           optional_string(*pipeline_object, "blendMode", pipeline.blend_mode, path, context,
                           diagnostics);
}

bool parse_root_document(const R5RenderGraphSourceDocument& source,
                         R5RenderGraphDescription& description, std::string& diagnostics)
{
    JsonValue root_value;
    if (!JsonParser(source.contents, source.path).parse(root_value, diagnostics))
        return false;
    const JsonValue::Object* root = object(root_value);
    if (!root)
        return schema_error(diagnostics, source.path, "root", "must be an object");
    if (!reject_unknown(*root, {"name", "barriers", "nodeFiles", "outputs"}, source.path, "root",
                        diagnostics) ||
        !required_string(*root, "name", description.name, source.path, "root", diagnostics))
    {
        return false;
    }

    if (member(*root, "barriers"))
    {
        std::string barriers;
        if (!required_string(*root, "barriers", barriers, source.path, "root", diagnostics))
            return false;
        constexpr std::array<std::string_view, 3> names = {"flush", "separate", "batched"};
        const auto found = std::ranges::find(names, barriers);
        if (found == names.end())
            return schema_error(diagnostics, source.path, "root.barriers",
                                "must be flush, separate or batched");
        description.barriers = static_cast<R5RenderGraphBarriers>(found - names.begin());
    }

    const JsonValue* node_files = member(*root, "nodeFiles");
    if (!node_files)
        return schema_error(diagnostics, source.path, "root", "field 'nodeFiles' is required");
    if (!string_array(*node_files, description.node_files, source.path, "root.nodeFiles",
                      diagnostics))
        return false;
    if (description.node_files.empty())
        return schema_error(diagnostics, source.path, "root.nodeFiles",
                            "must list at least one node file");

    const JsonValue::Object* outputs = nullptr;
    if (!required_object(*root, "outputs", outputs, source.path, "root", diagnostics))
        return false;
    for (const auto& entry : *outputs)
    {
        const JsonValue::Object* output_object = object(entry.second);
        const std::string context = "root.outputs." + entry.first;
        if (!output_object ||
            !reject_unknown(*output_object, {"source", "type"}, source.path, context, diagnostics))
        {
            return output_object ? false
                                 : schema_error(diagnostics, source.path, context,
                                                "root output must be an object");
        }
        R5RenderGraphRootOutput output;
        output.name = entry.first;
        if (!required_string(*output_object, "source", output.source, source.path, context,
                             diagnostics) ||
            !required_string(*output_object, "type", output.type, source.path, context,
                             diagnostics))
        {
            return false;
        }
        description.outputs.push_back(std::move(output));
    }
    return true;
}

bool parse_node_document(const R5RenderGraphSourceDocument& source, R5RenderGraphNode& node,
                         std::string& diagnostics)
{
    JsonValue node_value;
    if (!JsonParser(source.contents, source.path).parse(node_value, diagnostics))
        return false;
    const JsonValue::Object* root = object(node_value);
    if (!root)
        return schema_error(diagnostics, source.path, "node", "must be an object");
    if (!reject_unknown(
            *root,
            {"id", "kind", "program", "work", "inputs", "pushConstants", "outputs", "pipeline"},
            source.path, "node", diagnostics) ||
        !required_string(*root, "id", node.id, source.path, "node", diagnostics))
    {
        return false;
    }
    node.source_path = source.path;

    std::string kind;
    if (!required_string(*root, "kind", kind, source.path, "node", diagnostics))
        return false;
    if (kind == "graphics")
        node.kind = R5RenderGraphNodeKind::Graphics;
    else if (kind == "compute")
        node.kind = R5RenderGraphNodeKind::Compute;
    else if (kind == "transfer")
        node.kind = R5RenderGraphNodeKind::Transfer;
    else
        return schema_error(diagnostics, source.path, "node.kind", "unsupported node kind");

    if (const JsonValue* program_value = member(*root, "program"))
    {
        R5RenderGraphProgram program;
        if (!parse_program(*program_value, program, source.path, "node.program", diagnostics))
            return false;
        node.program = std::move(program);
    }
    if (const JsonValue* work_value = member(*root, "work"))
    {
        R5RenderGraphWork work;
        if (!parse_work(*work_value, work, source.path, "node.work", diagnostics))
            return false;
        node.work = std::move(work);
    }
    if (const JsonValue* inputs_value = member(*root, "inputs"))
    {
        if (!parse_inputs(*inputs_value, node.inputs, source.path, "node.inputs", diagnostics))
            return false;
    }
    if (const JsonValue* push_value = member(*root, "pushConstants"))
    {
        R5RenderGraphPushConstants push_constants;
        if (!parse_push_constants(*push_value, push_constants, source.path, "node.pushConstants",
                                  diagnostics))
        {
            return false;
        }
        node.push_constants = std::move(push_constants);
    }
    const JsonValue* outputs_value = member(*root, "outputs");
    if (!outputs_value ||
        !parse_outputs(*outputs_value, node.outputs, source.path, "node.outputs", diagnostics))
    {
        return outputs_value
                   ? false
                   : schema_error(diagnostics, source.path, "node", "field 'outputs' is required");
    }
    if (const JsonValue* pipeline_value = member(*root, "pipeline"))
    {
        R5RenderGraphPipeline pipeline;
        if (!parse_pipeline(*pipeline_value, pipeline, source.path, "node.pipeline", diagnostics))
            return false;
        node.pipeline = std::move(pipeline);
    }

    if (node.kind == R5RenderGraphNodeKind::Graphics)
    {
        if (!node.work &&
            (!node.program || !node.program->vertex || node.program->compute))
            return schema_error(diagnostics, source.path, "node.program",
                                "graphics nodes require a vertex stage or work contract and cannot use compute");
        if (node.work && !node.program && node.pipeline)
            return schema_error(diagnostics, source.path, "node.pipeline",
                                "work-driven graphics nodes own their pipeline state");
    }
    else if (node.kind == R5RenderGraphNodeKind::Compute)
    {
        if (!node.program || !node.program->compute || node.program->vertex ||
            node.program->fragment)
        {
            return schema_error(diagnostics, source.path, "node.program",
                                "compute nodes require only a compute stage");
        }
        if (node.pipeline)
            return schema_error(diagnostics, source.path, "node.pipeline",
                                "compute nodes cannot declare graphics pipeline state");
    }
    else if (node.program || node.pipeline)
    {
        return schema_error(diagnostics, source.path, "node",
                            "transfer nodes cannot declare shader programs or graphics pipelines");
    }
    return true;
}

struct GraphSymbol
{
    std::string type;
    std::size_t producer = NoProducer;
};

bool starts_with_builtin(std::string_view name)
{
    return name.size() > 8U && name.substr(0U, 8U) == "builtin.";
}
} // namespace

bool parse_r5_render_graph_root(const R5RenderGraphSourceDocument& root,
                                R5RenderGraphDescription& description, std::string& diagnostics)
{
    R5RenderGraphDescription candidate;
    diagnostics.clear();
    if (!parse_root_document(root, candidate, diagnostics))
        return false;
    description = std::move(candidate);
    return true;
}

bool parse_r5_render_graph(const R5RenderGraphSourceDocument& root,
                           const std::vector<R5RenderGraphSourceDocument>& node_documents,
                           R5RenderGraphDescription& description, std::string& diagnostics)
{
    R5RenderGraphDescription candidate;
    diagnostics.clear();
    if (!parse_r5_render_graph_root(root, candidate, diagnostics))
        return false;

    std::unordered_map<std::string, const R5RenderGraphSourceDocument*> documents;
    for (const R5RenderGraphSourceDocument& document : node_documents)
    {
        if (document.path.empty() || !documents.emplace(document.path, &document).second)
        {
            diagnostics = root.path + ": duplicate or empty node document path";
            return false;
        }
    }
    if (documents.size() != candidate.node_files.size())
    {
        diagnostics = root.path + ": node document set does not match root.nodeFiles";
        return false;
    }

    std::unordered_set<std::string> node_ids;
    for (const std::string& node_file : candidate.node_files)
    {
        const auto found = documents.find(node_file);
        if (found == documents.end())
        {
            diagnostics = root.path + ": listed node file '" + node_file + "' was not provided";
            return false;
        }
        R5RenderGraphNode node;
        if (!parse_node_document(*found->second, node, diagnostics))
            return false;
        if (!node_ids.emplace(node.id).second)
        {
            diagnostics = node.source_path + ": duplicate node id '" + node.id + "'";
            return false;
        }
        candidate.nodes.push_back(std::move(node));
    }

    description = std::move(candidate);
    return true;
}

namespace
{
struct Attachments
{
    // By location.
    std::map<std::uint32_t, std::string> colors;
    std::string depth;
    bool writes_depth = false;
    bool samples_depth = false;
    // Whether it draws on what the images hold.
    bool loads = true;

    bool operator==(const Attachments&) const = default;
};

Attachments attachments_of(const R5RenderGraphNode& node)
{
    Attachments result;
    const auto add = [&result](const R5RenderGraphBinding& binding, const std::string& source,
                         bool writes) {
        if (binding.resource_class == "color_attachment")
            result.colors.emplace(binding.location.value_or(0), source);
        else if (binding.resource_class == "depth_attachment")
        {
            result.depth = source;
            result.writes_depth = writes;
        }
    };
    for (const R5RenderGraphInput& input : node.inputs)
    {
        if (input.binding)
            add(*input.binding, input.source, input.access != "read");
    }
    for (const R5RenderGraphOutput& output : node.outputs)
    {
        if (!output.binding)
            continue;
        add(*output.binding, node.id + "." + output.name, true);
        result.loads = false;
    }
    result.samples_depth = std::ranges::any_of(node.inputs, [&](const R5RenderGraphInput& input) {
        return input.binding && input.binding->resource_class == "sampled_image" &&
            input.source == result.depth;
    });
    return result;
}

// Whether a node can draw in the render pass that the others have begun.
bool continues_pass(const R5RenderGraphDescription& description,
                    std::span<const std::size_t> pass, std::size_t index)
{
    const R5RenderGraphNode& node = description.nodes[index];
    const Attachments own = attachments_of(node);
    if (node.kind != R5RenderGraphNodeKind::Graphics || !own.loads ||
        (own.colors.empty() && own.depth.empty()))
    {
        return false;
    }
    return std::ranges::all_of(pass, [&](std::size_t member) {
        const Attachments other = attachments_of(description.nodes[member]);
        return description.nodes[member].kind == R5RenderGraphNodeKind::Graphics &&
            other.colors == own.colors && other.depth == own.depth &&
            !((other.samples_depth || own.samples_depth) &&
                (other.writes_depth || own.writes_depth));
    });
}

// Between compute and graphics work, and after each node that another one waits for, the
// GPU has to run empty. So this moves nodes together that need neither. The given order is
// a valid one, and decides where there is a choice.
std::vector<std::size_t> group_nodes(const R5RenderGraphDescription& description,
                                     const std::vector<std::vector<std::size_t>>& dependencies,
                                     std::span<const std::size_t> order)
{
    std::vector<std::vector<std::size_t>> passes;
    std::vector<std::size_t> pass_of(description.nodes.size(), NoProducer);
    // Whether a pass has to wait for another one, also through further passes.
    const auto waits = [&](std::size_t pass, std::size_t other) {
        std::vector<std::size_t> found = {pass};
        for (std::size_t position = 0; position != found.size(); ++position)
        {
            for (const std::size_t index : passes[found[position]])
            {
                for (const std::size_t dependency : dependencies[index])
                {
                    if (!std::ranges::contains(found, pass_of[dependency]))
                        found.push_back(pass_of[dependency]);
                }
            }
        }
        return std::ranges::contains(found, other);
    };
    for (const std::size_t index : order)
    {
        std::size_t pass = passes.size();
        for (const std::size_t dependency : dependencies[index])
        {
            const std::size_t candidate = pass_of[dependency];
            if (dependency == passes[candidate].back() &&
                continues_pass(description, passes[candidate], index) &&
                std::ranges::none_of(dependencies[index], [&](std::size_t other) {
                    return pass_of[other] != candidate && waits(pass_of[other], candidate);
                }))
            {
                pass = candidate;
            }
        }
        if (pass == passes.size())
            passes.emplace_back();
        passes[pass].push_back(index);
        pass_of[index] = pass;
    }

    std::vector<std::size_t> result;
    std::vector<std::uint8_t> done(passes.size(), 0U);
    bool compute = true;
    while (result.size() != order.size())
    {
        std::vector<std::size_t> batch;
        const auto collect = [&] {
            for (std::size_t pass = 0; pass != passes.size(); ++pass)
            {
                const bool ready = !done[pass] &&
                    std::ranges::all_of(passes[pass], [&](std::size_t index) {
                        return std::ranges::all_of(dependencies[index], [&](std::size_t dependency) {
                            return pass_of[dependency] == pass || done[pass_of[dependency]];
                        });
                    });
                if (ready && compute == (description.nodes[passes[pass].front()].kind ==
                        R5RenderGraphNodeKind::Compute))
                    batch.push_back(pass);
            }
        };
        collect();
        if (batch.empty())
        {
            compute = !compute;
            collect();
        }
        for (const std::size_t pass : batch)
        {
            done[pass] = 1U;
            result.insert(result.end(), passes[pass].begin(), passes[pass].end());
        }
    }
    return result;
}
} // namespace

std::vector<R5RenderGraphNodeGroup> r5_render_graph_groups(
    const R5RenderGraphDescription& description, const R5CompiledRenderGraph& compiled)
{
    std::vector<R5RenderGraphNodeGroup> groups(compiled.nodes.size());
    if (compiled.barriers != R5RenderGraphBarriers::Batched)
    {
        for (std::uint32_t index = 0; index != groups.size(); ++index)
            groups[index] = {index, index};
        return groups;
    }
    std::vector<std::size_t> pass;
    for (std::size_t index = 0; index != groups.size(); ++index)
    {
        const R5CompiledRenderGraphNode& node = compiled.nodes[index];
        if (index != 0)
        {
            const R5RenderGraphNodeGroup last = groups[index - 1];
            const auto in_batch = [&](std::size_t dependency) {
                return groups[dependency].batch == last.batch; };
            const auto in_pass = [&](std::size_t dependency) {
                return groups[dependency].pass == last.pass; };
            const bool continues = std::ranges::contains(node.dependencies, index - 1) &&
                continues_pass(description, pass, node.description_index) &&
                std::ranges::all_of(node.dependencies, [&](std::size_t dependency) {
                    return in_pass(dependency) || !in_batch(dependency); });
            const bool waits = !continues && (std::ranges::any_of(node.dependencies, in_batch) ||
                (description.nodes[node.description_index].kind == R5RenderGraphNodeKind::Compute) !=
                    (description.nodes[pass.back()].kind == R5RenderGraphNodeKind::Compute));
            groups[index] = {last.batch + (waits ? 1U : 0U), last.pass + (continues ? 0U : 1U)};
            if (!continues)
                pass.clear();
        }
        pass.push_back(node.description_index);
    }
    return groups;
}

bool compile_r5_render_graph(const R5RenderGraphDescription& description,
                             const std::vector<R5RenderGraphBuiltin>& builtins,
                             R5CompiledRenderGraph& compiled, std::string& diagnostics)
{
    R5CompiledRenderGraph candidate;
    candidate.name = description.name;
    candidate.barriers = description.barriers;
    diagnostics.clear();
    if (description.name.empty())
    {
        diagnostics = "Render graph name is empty";
        return false;
    }

    std::unordered_map<std::string, GraphSymbol> symbols;
    for (const R5RenderGraphBuiltin& builtin : builtins)
    {
        if (!starts_with_builtin(builtin.name) || builtin.type.empty() ||
            !symbols.emplace(builtin.name, GraphSymbol{builtin.type, NoProducer}).second)
        {
            diagnostics = "Render graph has an invalid or duplicate builtin '" + builtin.name + "'";
            return false;
        }
    }

    std::unordered_map<std::string, std::size_t> node_indices;
    for (std::size_t index = 0U; index != description.nodes.size(); ++index)
    {
        const R5RenderGraphNode& node = description.nodes[index];
        if (node.id.empty() || !node_indices.emplace(node.id, index).second)
        {
            diagnostics = "Render graph has an empty or duplicate node id '" + node.id + "'";
            return false;
        }
        for (const R5RenderGraphOutput& output : node.outputs)
        {
            const std::string symbol_name = node.id + "." + output.name;
            if (output.name.empty() || output.type.empty() || starts_with_builtin(symbol_name) ||
                !symbols.emplace(symbol_name, GraphSymbol{output.type, index}).second)
            {
                diagnostics =
                    node.source_path + ": invalid or duplicate output '" + symbol_name + "'";
                return false;
            }
        }
    }

    std::vector<std::vector<std::size_t>> dependencies(description.nodes.size());
    // An in-place writer runs after every node that reads the contents it
    // replaces. Such an edge orders live nodes but keeps no reader alive.
    std::vector<std::vector<std::size_t>> replaced_readers(description.nodes.size());
    std::unordered_map<std::string, std::vector<std::size_t>> readers;
    std::unordered_map<std::string, std::size_t> latest_writers;
    const auto resolve = [&](std::size_t consumer, std::string_view source, std::string_view type,
                             std::string_view context) -> bool {
        const auto found = symbols.find(std::string(source));
        if (found == symbols.end())
        {
            diagnostics = description.nodes[consumer].source_path + ": " + std::string(context) +
                          " source '" + std::string(source) + "' does not exist";
            return false;
        }
        if (found->second.type != type)
        {
            diagnostics = description.nodes[consumer].source_path + ": " + std::string(context) +
                          " expects '" + std::string(type) + "' but source '" +
                          std::string(source) + "' provides '" + found->second.type + "'";
            return false;
        }
        const auto latest = latest_writers.find(std::string(source));
        const std::size_t producer = latest != latest_writers.end() ?
            latest->second : found->second.producer;
        if (producer != NoProducer)
            dependencies[consumer].push_back(producer);
        return true;
    };

    for (std::size_t index = 0U; index != description.nodes.size(); ++index)
    {
        const R5RenderGraphNode& node = description.nodes[index];
        if (node.work)
        {
            if (!resolve(index, node.work->source, node.work->type, "work"))
                return false;
            if (!node.work->count_source.empty() &&
                !resolve(index, node.work->count_source, "storage_buffer<uint>",
                    "work count"))
            {
                return false;
            }
        }
        for (const R5RenderGraphInput& input : node.inputs)
        {
            if (!resolve(index, input.source, input.type, "input '" + input.name + "'"))
                return false;
            std::vector<std::size_t>& source_readers = readers[input.source];
            if (input.access != "read_write")
            {
                source_readers.push_back(index);
                continue;
            }
            for (const std::size_t reader : source_readers)
            {
                if (reader != index)
                    replaced_readers[index].push_back(reader);
            }
            source_readers.clear();
            latest_writers[input.source] = index;
        }
        if (node.push_constants)
        {
            for (const R5RenderGraphPushConstantValue& value : node.push_constants->values)
            {
                if (!resolve(index, value.source, value.type, "push constant '" + value.name + "'"))
                {
                    return false;
                }
            }
        }
        auto& node_dependencies = dependencies[index];
        std::sort(node_dependencies.begin(), node_dependencies.end(),
                  [&description](std::size_t left, std::size_t right) {
                      return description.nodes[left].id < description.nodes[right].id;
                  });
        node_dependencies.erase(std::unique(node_dependencies.begin(), node_dependencies.end()),
                                node_dependencies.end());
    }

    const R5RenderGraphRootOutput* frame = nullptr;
    std::vector<std::size_t> roots;
    for (const R5RenderGraphRootOutput& output : description.outputs)
    {
        if (output.name == "frame")
        {
            if (frame)
            {
                diagnostics = "Render graph declares more than one frame output";
                return false;
            }
            frame = &output;
            if (output.type != R5PresentFrameType)
            {
                diagnostics =
                    "Root frame output must use type '" + std::string(R5PresentFrameType) + "'";
                return false;
            }
        }
        const auto found = symbols.find(output.source);
        if (found == symbols.end())
        {
            diagnostics =
                "Root output '" + output.name + "' source '" + output.source + "' does not exist";
            return false;
        }
        if (found->second.type != output.type)
        {
            diagnostics = "Root output '" + output.name + "' expects '" + output.type +
                          "' but source provides '" + found->second.type + "'";
            return false;
        }
        if (output.name == "frame" && found->second.producer == NoProducer)
        {
            diagnostics = "Root frame output must be produced by a graph node";
            return false;
        }
        const auto latest = latest_writers.find(output.source);
        const std::size_t producer = latest != latest_writers.end() ?
            latest->second : found->second.producer;
        if (producer != NoProducer)
            roots.push_back(producer);
    }
    if (!frame)
    {
        diagnostics = "Render graph is missing required root output 'frame'";
        return false;
    }

    std::vector<std::uint8_t> state(description.nodes.size(), 0U);
    const auto visit_cycle = [&](auto&& self, std::size_t index) -> bool {
        if (state[index] == 2U)
            return true;
        if (state[index] == 1U)
        {
            diagnostics =
                "Render graph dependency cycle reaches node '" + description.nodes[index].id + "'";
            return false;
        }
        state[index] = 1U;
        for (const std::size_t dependency : dependencies[index])
        {
            if (!self(self, dependency))
                return false;
        }
        for (const std::size_t reader : replaced_readers[index])
        {
            if (!self(self, reader))
                return false;
        }
        state[index] = 2U;
        return true;
    };
    std::vector<std::size_t> all_nodes(description.nodes.size());
    for (std::size_t index = 0U; index != all_nodes.size(); ++index)
        all_nodes[index] = index;
    std::sort(all_nodes.begin(), all_nodes.end(),
              [&description](std::size_t left, std::size_t right) {
                  return description.nodes[left].id < description.nodes[right].id;
              });
    for (const std::size_t index : all_nodes)
    {
        if (!visit_cycle(visit_cycle, index))
            return false;
    }

    std::sort(roots.begin(), roots.end(), [&description](std::size_t left, std::size_t right) {
        return description.nodes[left].id < description.nodes[right].id;
    });
    roots.erase(std::unique(roots.begin(), roots.end()), roots.end());
    std::vector<std::uint8_t> live(description.nodes.size(), 0U);
    const auto mark_live = [&](auto&& self, std::size_t index) -> void {
        if (live[index])
            return;
        live[index] = 1U;
        for (const std::size_t dependency : dependencies[index])
            self(self, dependency);
    };
    for (const std::size_t root : roots)
        mark_live(mark_live, root);
    std::vector<std::size_t> compiled_indices(description.nodes.size(), NoProducer);
    std::vector<std::size_t> live_nodes;
    const auto append_live = [&](auto&& self, std::size_t index) -> void {
        if (compiled_indices[index] != NoProducer)
            return;
        for (const std::size_t reader : replaced_readers[index])
        {
            if (live[reader])
                dependencies[index].push_back(reader);
        }
        for (const std::size_t dependency : dependencies[index])
            self(self, dependency);
        compiled_indices[index] = live_nodes.size();
        live_nodes.push_back(index);
    };
    for (const std::size_t root : roots)
        append_live(append_live, root);
    for (const std::size_t index : description.barriers == R5RenderGraphBarriers::Batched ?
             group_nodes(description, dependencies, live_nodes) : live_nodes)
    {
        R5CompiledRenderGraphNode compiled_node;
        compiled_node.id = description.nodes[index].id;
        compiled_node.source_path = description.nodes[index].source_path;
        compiled_node.description_index = index;
        for (const std::size_t dependency : dependencies[index])
            compiled_node.dependencies.push_back(compiled_indices[dependency]);
        compiled_indices[index] = candidate.nodes.size();
        candidate.nodes.push_back(std::move(compiled_node));
    }

    candidate.frame_source = frame->source;
    candidate.frame_type = frame->type;
    compiled = std::move(candidate);
    return true;
}
} // namespace xray::render::r5
