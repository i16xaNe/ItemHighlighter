#include "ConfigKey.h"
#include <Windows.h>
#include <compressapi.h>
#include <wincrypt.h>
#include <cstdint>
#include <memory>
#include <type_traits>

namespace items {
namespace {

constexpr std::string_view keyPrefix = "IH1.";
constexpr size_t maxSettingsSize = 1024 * 1024;
constexpr size_t maxCompressedSize = 2 * maxSettingsSize;

void removeDefaults(json& value, const json& defaults) {
    for (const auto& [key, defaultValue] : defaults.items()) {
        const auto field = value.find(key);
        if (field != value.end() && *field == defaultValue)
            value.erase(field);
    }
}

std::string compactConfiguration(const Settings& settings) {
    static const json settingsDefaults = Settings{};
    static const json profileDefaults = Profile{};
    static const json ruleGroupDefaults = RuleGroup{};
    static const json ruleDefaults = json::object().get<Rule>();
    static const json conditionDefaults = Condition{};
    static const json criterionDefaults = Criterion{};

    json payload = settings;
    for (auto& profile : payload.at("profiles")) {
        for (auto& group : profile.at("ruleGroups"))
            removeDefaults(group, ruleGroupDefaults);
        for (auto& rule : profile.at("rules")) {
            for (auto& condition : rule.at("conditions"))
                removeDefaults(condition, conditionDefaults);
            for (auto& criterion : rule.at("criteria"))
                removeDefaults(criterion, criterionDefaults);

            // Legacy rules with conditions default to one required match if the field is absent.
            const bool keepZero = !rule.at("conditions").empty() && rule.at("minRequired") == 0;
            removeDefaults(rule, ruleDefaults);
            if (keepZero)
                rule["minRequired"] = 0;
        }
        removeDefaults(profile, profileDefaults);
    }
    removeDefaults(payload, settingsDefaults);
    payload["version"] = settings.fileVersion();
    return payload.dump();
}

uint32_t checksum(std::string_view text) {
    uint32_t crc = 0xffffffffu;
    for (unsigned char ch : text) {
        crc ^= ch;
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0u);
    }
    return ~crc;
}

std::string encodeBase64(const std::vector<BYTE>& data) {
    constexpr DWORD flags = CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF;
    const auto length = static_cast<DWORD>(data.size());
    DWORD size = 0;
    if (!CryptBinaryToStringA(data.data(), length, flags, nullptr, &size))
        throw std::runtime_error("could not size key");
    std::string encoded(size, '\0');
    if (!CryptBinaryToStringA(data.data(), length, flags, encoded.data(), &size))
        throw std::runtime_error("could not encode key");
    encoded.resize(size);
    std::replace(encoded.begin(), encoded.end(), '+', '-');
    std::replace(encoded.begin(), encoded.end(), '/', '_');
    encoded.resize(encoded.find_last_not_of('=') + 1);
    return encoded;
}

std::vector<BYTE> decodeBase64(std::string_view key) {
    constexpr DWORD flags = CRYPT_STRING_BASE64 | CRYPT_STRING_STRICT;
    if (key.empty() || key.size() > 4 * ((maxCompressedSize + 2) / 3) ||
        key.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") != key.npos)
        throw std::runtime_error("invalid key encoding");
    std::string encoded(key);
    std::replace(encoded.begin(), encoded.end(), '-', '+');
    std::replace(encoded.begin(), encoded.end(), '_', '/');
    encoded.append((4 - encoded.size() % 4) % 4, '=');
    const auto length = static_cast<DWORD>(encoded.size());
    DWORD size = 0;
    if (!CryptStringToBinaryA(encoded.data(), length, flags, nullptr, &size, nullptr, nullptr) ||
        !size || size > maxCompressedSize)
        throw std::runtime_error("could not size key data");
    std::vector<BYTE> decoded(size);
    if (!CryptStringToBinaryA(encoded.data(), length, flags, decoded.data(), &size, nullptr, nullptr))
        throw std::runtime_error("could not decode key");
    decoded.resize(size);
    return decoded;
}

}

std::string exportConfigKey(const Settings& settings) {
    const auto text = compactConfiguration(settings);
    if (text.size() > maxSettingsSize)
        throw std::runtime_error("configuration too large");

    COMPRESSOR_HANDLE handle = nullptr;
    if (!CreateCompressor(COMPRESS_ALGORITHM_MSZIP, nullptr, &handle))
        throw std::runtime_error("could not create compressor");
    const std::unique_ptr<std::remove_pointer_t<COMPRESSOR_HANDLE>, decltype(&CloseCompressor)> compressor(
        handle, CloseCompressor);
    SIZE_T size = 0;
    if (Compress(handle, text.data(), text.size(), nullptr, 0, &size) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER || !size || size > maxCompressedSize - sizeof(uint32_t))
        throw std::runtime_error("could not size compressed configuration");
    std::vector<BYTE> data(size);
    if (!Compress(handle, text.data(), text.size(), data.data(), data.size(), &size))
        throw std::runtime_error("could not compress configuration");
    data.resize(size);
    const uint32_t crc = checksum(text);
    for (size_t byte = 0; byte < sizeof(crc); ++byte)
        data.push_back(static_cast<BYTE>(crc >> (8 * byte)));
    return std::string(keyPrefix) + encodeBase64(data);
}

Settings importConfigKey(std::string_view key) {
    const auto first = key.find_first_not_of(" \t\r\n");
    if (first == key.npos)
        throw std::runtime_error("empty configuration key");
    key = key.substr(first, key.find_last_not_of(" \t\r\n") - first + 1);
    if (!key.starts_with(keyPrefix))
        throw std::runtime_error("unsupported configuration key");
    const auto data = decodeBase64(key.substr(keyPrefix.size()));
    uint32_t expected = 0;
    if (data.size() <= sizeof(expected))
        throw std::runtime_error("truncated configuration key");
    const auto compressedSize = data.size() - sizeof(expected);
    for (size_t byte = 0; byte < sizeof(expected); ++byte)
        expected |= static_cast<uint32_t>(data[compressedSize + byte]) << (8 * byte);

    DECOMPRESSOR_HANDLE handle = nullptr;
    if (!CreateDecompressor(COMPRESS_ALGORITHM_MSZIP, nullptr, &handle))
        throw std::runtime_error("could not create decompressor");
    const std::unique_ptr<std::remove_pointer_t<DECOMPRESSOR_HANDLE>, decltype(&CloseDecompressor)> decompressor(
        handle, CloseDecompressor);
    SIZE_T size = 0;
    if (Decompress(handle, data.data(), compressedSize, nullptr, 0, &size) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER || !size || size > maxSettingsSize)
        throw std::runtime_error("invalid compressed configuration size");
    std::string text(size, '\0');
    if (!Decompress(handle, data.data(), compressedSize, text.data(), text.size(), &size) ||
        size != text.size() || checksum(text) != expected)
        throw std::runtime_error("could not decompress configuration");

    // The configuration schema needs only a few nesting levels. Reject excessive
    // depth before constructing the JSON tree from an imported key.
    const auto depthLimit = [](int depth, json::parse_event_t event, json&) {
        if (depth > 16 && (event == json::parse_event_t::array_start || event == json::parse_event_t::object_start))
            throw std::runtime_error("configuration nested too deeply");
        return true;
    };
    auto settings = json::parse(text, depthLimit).get<Settings>();
    settings.validate();
    return settings;
}

}
