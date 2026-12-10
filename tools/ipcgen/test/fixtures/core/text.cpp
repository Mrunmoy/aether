#include "labels_core.h"
#include "labels_core.hpp"

#include <array>
#include <cstdlib>
#include <cstring>
#define CHECK(x)                                                                                   \
    do                                                                                             \
    {                                                                                              \
        if (!(x))                                                                                  \
            std::abort();                                                                          \
    } while (false)
namespace api = aether::generated::labels;
static void valid(const std::uint8_t* text, std::size_t length)
{
    std::array<std::uint8_t, 10> golden{};
    golden[0] = static_cast<std::uint8_t>(length);
    std::memcpy(golden.data() + 2, text, length);
    api::text cpp{};
    labels_text c{};
    CHECK(api::decode_text({golden.data(), length + 2}, cpp) == api::codec_status::ok);
    CHECK(labels_decode_text(golden.data(), length + 2, &c) == LABELS_OK);
    CHECK(cpp.label.size == length && c.label.size == length);
    CHECK(std::memcmp(cpp.label.values.data(), text, length) == 0);
    CHECK(std::memcmp(c.label.values, text, length) == 0);
    std::array<std::uint8_t, 10> output{};
    std::size_t size = 99;
    CHECK(api::encode_text(cpp, output).size == length + 2 && output == golden);
    output.fill(0);
    CHECK(labels_encode_text(&c, output.data(), output.size(), &size) == LABELS_OK &&
          size == length + 2 && output == golden);
    output.fill(0x5a);
    const auto before = output;
    CHECK(api::encode_text(cpp, {output.data(), length + 1}).status ==
              api::codec_status::insufficient_capacity &&
          output == before);
    size = 99;
    CHECK(labels_encode_text(&c, output.data(), length + 1, &size) == LABELS_CAPACITY &&
          size == 99 && output == before);
}
static void invalid(const std::uint8_t* bytes, std::size_t size)
{
    api::text cpp{};
    labels_text c{};
    cpp.label.size = 1;
    cpp.label.values[0] = 'X';
    c.label.size = 1;
    c.label.values[0] = 'X';
    const auto before = cpp;
    const auto c_before = c;
    CHECK(api::decode_text({bytes, size}, cpp) != api::codec_status::ok);
    CHECK(labels_decode_text(bytes, size, &c) != LABELS_OK);
    CHECK(std::memcmp(&cpp, &before, sizeof(cpp)) == 0 &&
          std::memcmp(&c, &c_before, sizeof(c)) == 0);
    if (size >= 2 && bytes[0] <= 8 && bytes[1] == 0 &&
        size == static_cast<std::size_t>(bytes[0]) + 2)
    {
        cpp.label.size = bytes[0];
        c.label.size = bytes[0];
        std::memcpy(cpp.label.values.data(), bytes + 2, bytes[0]);
        std::memcpy(c.label.values, bytes + 2, bytes[0]);
        std::array<std::uint8_t, 10> out{};
        out.fill(0x5a);
        const auto original = out;
        std::size_t written = 99;
        CHECK(api::encode_text(cpp, out).status == api::codec_status::invalid_value &&
              out == original);
        CHECK(labels_encode_text(&c, out.data(), out.size(), &written) == LABELS_VALUE &&
              out == original && written == 99);
    }
}
int main()
{
    const std::uint8_t ascii[] = {'a', 0, 'b', 'c', 'd', 'e', 'f', 'g'};
    const std::uint8_t unicode[] = {0xf0, 0x90, 0x80, 0x80, 0xf4, 0x8f, 0xbf, 0xbf};
    const std::uint8_t boundary[] = {0xc2, 0x80, 0xe0, 0xa0, 0x80, 0xed, 0x9f, 0xbf};
    valid(ascii, 0);
    valid(ascii, 8);
    valid(unicode, 8);
    valid(boundary, 8);
    const std::uint8_t bad[][10] = {{1, 0, 0x80},
                                    {2, 0, 0xc0, 0x80},
                                    {3, 0, 0xe0, 0x80, 0x80},
                                    {3, 0, 0xed, 0xa0, 0x80},
                                    {4, 0, 0xf4, 0x90, 0x80, 0x80},
                                    {4, 0, 0xf0, 0x80, 0x80, 0x80},
                                    {1, 0, 0xf5},
                                    {2, 0, 0xe2, 0x82},
                                    {2, 0, 0xc2, 0x41},
                                    {9, 0},
                                    {1, 1},
                                    {2, 0, 'a'},
                                    {0, 0, 'a'}};
    const std::size_t sizes[] = {3, 4, 5, 5, 6, 6, 3, 4, 4, 2, 2, 3, 3};
    for (std::size_t i = 0; i < std::size(sizes); ++i)
        invalid(bad[i], sizes[i]);
}
