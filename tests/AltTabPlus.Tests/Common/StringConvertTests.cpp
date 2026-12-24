#include <gtest/gtest.h>

#include "AltTabPlus.Common/StringConvert.h"

using namespace AltTabPlus::Common;

TEST(StringConvert, EmptyStringsRoundTrip)
{
    EXPECT_EQ(ToUtf8(L""), "");
    EXPECT_EQ(ToUtf16(""), L"");
}

TEST(StringConvert, AsciiRoundTrip)
{
    EXPECT_EQ(ToUtf8(L"Visual Studio Code"), "Visual Studio Code");
    EXPECT_EQ(ToUtf16("Visual Studio Code"), L"Visual Studio Code");
}

TEST(StringConvert, NonAsciiRoundTrip)
{
    // "Größe – 日本語 🚀" (includes a surrogate pair)
    const std::wstring wide = L"Größe – 日本語 \U0001F680";
    const std::string utf8  = "Gr\xc3\xb6\xc3\x9f"
                              "e \xe2\x80\x93 \xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e \xf0\x9f\x9a\x80";
    EXPECT_EQ(ToUtf8(wide), utf8);
    EXPECT_EQ(ToUtf16(utf8), wide);
}

TEST(StringConvert, EmbeddedNullsArePreserved)
{
    const std::wstring wide(L"a\0b", 3);
    const std::string utf8 = ToUtf8(wide);
    ASSERT_EQ(utf8.size(), 3u);
    EXPECT_EQ(ToUtf16(utf8), wide);
}

TEST(StringConvert, InvalidUtf8BecomesReplacementCharacter)
{
    EXPECT_EQ(ToUtf16("a\xff"
                      "b"),
              L"a�b");
}

TEST(StringConvert, UnpairedSurrogateBecomesReplacementCharacter)
{
    const std::wstring broken = {L'a', static_cast<wchar_t>(0xD800), L'b'};
    EXPECT_EQ(ToUtf8(broken), "a\xef\xbf\xbd"
                              "b");
}
