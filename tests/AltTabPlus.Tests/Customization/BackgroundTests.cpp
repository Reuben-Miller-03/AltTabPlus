#include <gtest/gtest.h>

#include <algorithm>
#include <map>

#include "AltTabPlus.Customization/Background.h"
#include "AltTabPlus.Customization/Effects.h"
#include "AltTabPlus.Customization/JsonReader.h"
#include "AltTabPlus.Customization/Layout.h"
#include "AltTabPlus.Customization/Theme.h"

using namespace AltTabPlus::Customization;
using AltTabPlus::Settings::ParseJson;
using Severity = ValidationIssue::Severity;

namespace
{
    Json Parse(const char* text)
    {
        auto result = ParseJson(text);
        EXPECT_TRUE(result) << result.error;
        return result.value.value_or(Json::object());
    }

    BackgroundSpec Read(const char* json, std::vector<ValidationIssue>* issues = nullptr)
    {
        std::vector<ValidationIssue> local;
        JsonReader read(issues ? issues : &local);
        BackgroundSpec spec;
        ParseBackground(Parse(json), "background", "", read, spec);
        return spec;
    }

    Bitmap Solid(int width, int height, std::uint32_t argb)
    {
        Bitmap bitmap;
        bitmap.width  = width;
        bitmap.height = height;
        bitmap.pixels.assign(static_cast<std::size_t>(width) * height, argb);
        return bitmap;
    }

    // Files by name: what Probe and Still return.
    class FakeProbe : public IMediaProbe
    {
    public:
        std::map<std::wstring, MediaInfo> infos;
        std::map<std::wstring, Bitmap> stills;
        std::vector<std::pair<std::wstring, int>> stillCalls;

        std::optional<MediaInfo> Probe(const std::filesystem::path& file) override
        {
            auto found = infos.find(file.wstring());
            return found == infos.end() ? std::nullopt : std::optional<MediaInfo>(found->second);
        }
        std::optional<Bitmap> Still(const std::filesystem::path& file, int maxEdge) override
        {
            stillCalls.emplace_back(file.wstring(), maxEdge);
            auto found = stills.find(file.wstring());
            if (found == stills.end())
                return std::nullopt;
            return Downscale(found->second, maxEdge);
        }
    };

    ResolvedTheme DarkTheme()
    {
        return ResolveTheme(ThemeDocument{}, true, SystemColors{});
    }

    bool Has(const std::vector<ValidationIssue>& issues, std::string_view text)
    {
        return std::any_of(issues.begin(), issues.end(),
                           [&](const auto& i) { return i.message.find(text) != std::string::npos; });
    }
}

TEST(Background, ReadsEveryField)
{
    std::vector<ValidationIssue> issues;
    const auto spec = Read(R"({"background": {"kind": "gradient", "gradient": "radial",
        "stops": ["system:accent", {"color": "{cardBackground}@50", "offset": 0.7}, "#000000"], "angle": 45,
        "fit": "tile", "alignment": "bottomRight", "crop": {"x": 0.1, "y": 0.2, "width": 0.5, "height": 0.5},
        "scale": 2, "opacity": 0.8, "blur": 12, "tint": "#FF0000", "tintOpacity": 0.25, "scrim": "auto",
        "loop": false, "playbackRate": 0.5}})",
                           &issues);
    EXPECT_TRUE(issues.empty()) << issues.front().message;
    EXPECT_EQ(spec.kind, BackgroundKind::Gradient);
    EXPECT_TRUE(spec.radial);
    ASSERT_EQ(spec.stops.size(), 3u);
    EXPECT_DOUBLE_EQ(spec.stops[1].offset, 0.7);
    EXPECT_DOUBLE_EQ(spec.stops[0].offset, -1);
    EXPECT_EQ(spec.fit, BackgroundFit::Tile);
    EXPECT_DOUBLE_EQ(spec.alignX, 1);
    EXPECT_DOUBLE_EQ(spec.alignY, 1);
    EXPECT_DOUBLE_EQ(spec.crop.width, 0.5);
    EXPECT_EQ(spec.scrim, "auto");
    EXPECT_FALSE(spec.loop);

    // Round trip.
    JsonReader read(&issues);
    BackgroundSpec again;
    ParseBackground(Json{{"background", BackgroundToJson(spec)}}, "background", "", read, again);
    EXPECT_EQ(again, spec);
}

TEST(Background, RefusesUrlsBadCropsAndSound)
{
    std::vector<ValidationIssue> issues;
    auto spec = Read(R"({"background": {"kind": "image", "source": "https://example.com/a.png"}})", &issues);
    EXPECT_TRUE(spec.source.empty());
    EXPECT_TRUE(Has(issues, "internet"));

    issues.clear();
    spec = Read(R"({"background": {"crop": {"x": 0.8, "width": 0.5}}})", &issues);
    EXPECT_EQ(spec.crop, FractionRect{});
    EXPECT_FALSE(issues.empty());

    issues.clear();
    Read(R"({"background": {"muted": false}})", &issues);
    EXPECT_TRUE(Has(issues, "always muted"));

    issues.clear();
    Read(R"({"background": {"kind": "gradient", "stops": ["#000000"]}})", &issues);
    EXPECT_FALSE(issues.empty());
}

TEST(Background, SniffsByContent)
{
    const std::uint8_t png[]  = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    const std::uint8_t jpeg[] = {0xFF, 0xD8, 0xFF, 0xE0};
    const std::uint8_t gif[]  = {'G', 'I', 'F', '8', '9', 'a'};
    const std::uint8_t webp[] = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'E', 'B', 'P'};
    const std::uint8_t mp4[]  = {0, 0, 0, 0x18, 'f', 't', 'y', 'p', 'i', 's', 'o', 'm'};
    const std::uint8_t webm[] = {0x1A, 0x45, 0xDF, 0xA3};
    const std::uint8_t exe[]  = {'M', 'Z', 0x90, 0};
    const std::uint8_t text[] = {'h', 'e', 'l', 'l', 'o'};
    EXPECT_EQ(SniffMedia(png), MediaType::Png);
    EXPECT_EQ(SniffMedia(jpeg), MediaType::Jpeg);
    EXPECT_EQ(SniffMedia(gif), MediaType::Gif);
    EXPECT_EQ(SniffMedia(webp), MediaType::WebP);
    EXPECT_EQ(SniffMedia(mp4), MediaType::Mp4);
    EXPECT_EQ(SniffMedia(webm), MediaType::WebM);
    EXPECT_EQ(SniffMedia(exe), MediaType::Unknown);
    EXPECT_EQ(SniffMedia(text), MediaType::Unknown);
    EXPECT_EQ(SniffMedia({}), MediaType::Unknown);
}

TEST(Background, EnforcesLimits)
{
    MediaInfo ok{MediaType::Png, 1000, 1920, 1080, 1};
    EXPECT_FALSE(CheckMedia(ok, BackgroundKind::Image));
    auto big     = ok;
    big.fileSize = kMaxMediaFileBytes + 1;
    EXPECT_TRUE(CheckMedia(big, BackgroundKind::Image));
    auto huge  = ok;
    huge.width = huge.height = 5000; // 100 MB decoded
    EXPECT_TRUE(CheckMedia(huge, BackgroundKind::Image));
    auto frames   = ok;
    frames.type   = MediaType::Gif;
    frames.frames = 301;
    EXPECT_TRUE(CheckMedia(frames, BackgroundKind::AnimatedImage));
    MediaInfo video{MediaType::Mp4, 1000, 3840, 2160, 1};
    EXPECT_FALSE(CheckMedia(video, BackgroundKind::Video)) << "4K is allowed";
    video.width = 7680;
    EXPECT_TRUE(CheckMedia(video, BackgroundKind::Video));
    EXPECT_TRUE(CheckMedia(ok, BackgroundKind::Video)) << "a picture isn't a video";
    EXPECT_TRUE(CheckMedia(MediaInfo{MediaType::Mp4, 10, 640, 360, 1}, BackgroundKind::Image));
    EXPECT_TRUE(CheckMedia(MediaInfo{}, BackgroundKind::Image));
}

TEST(Background, PlacesFillFitStretchAndCenter)
{
    const Rect area{0, 0, 400, 200};
    BackgroundSpec spec;
    spec.fit   = BackgroundFit::Fill;
    auto tiles = PlaceBackground(spec, 100, 100, area); // square in a 2:1 area: 400×400, centred
    ASSERT_EQ(tiles.size(), 1u);
    EXPECT_EQ(tiles[0].image, (Rect{0, -100, 400, 400}));
    EXPECT_EQ(tiles[0].clip, area);

    spec.fit = BackgroundFit::Fit;
    tiles    = PlaceBackground(spec, 100, 100, area);
    EXPECT_EQ(tiles[0].image, (Rect{100, 0, 200, 200}));
    EXPECT_EQ(tiles[0].clip, (Rect{100, 0, 200, 200}));

    spec.fit = BackgroundFit::Stretch;
    tiles    = PlaceBackground(spec, 100, 100, area);
    EXPECT_EQ(tiles[0].image, area);

    spec.fit    = BackgroundFit::Center;
    spec.alignX = 0;
    spec.alignY = 1;
    tiles       = PlaceBackground(spec, 100, 50, area); // bottom left, own size
    EXPECT_EQ(tiles[0].image, (Rect{0, 150, 100, 50}));
}

TEST(Background, CropShowsOnlyPartOfThePicture)
{
    BackgroundSpec spec;
    spec.fit         = BackgroundFit::Stretch;
    spec.crop        = {0.5, 0, 0.5, 1}; // the right half
    const auto tiles = PlaceBackground(spec, 200, 100, Rect{0, 0, 100, 100});
    ASSERT_EQ(tiles.size(), 1u);
    // The right half stretched over the area: the whole picture is twice as wide, shifted left.
    EXPECT_EQ(tiles[0].image, (Rect{-100, 0, 200, 100}));
    EXPECT_EQ(tiles[0].clip, (Rect{0, 0, 100, 100}));
}

TEST(Background, TilesCoverTheAreaAndAreCapped)
{
    BackgroundSpec spec;
    spec.fit    = BackgroundFit::Tile;
    spec.alignX = spec.alignY = 0;
    const Rect area{0, 0, 250, 120};
    const auto tiles = PlaceBackground(spec, 100, 50, area);
    EXPECT_EQ(tiles.size(), 9u); // 3 × 3
    for (const auto& tile : tiles)
        EXPECT_TRUE(area.Contains(tile.clip));
    EXPECT_EQ(tiles.front().image, (Rect{0, 0, 100, 50}));
    EXPECT_EQ(PlaceBackground(spec, 1.5, 1.5, Rect{0, 0, 4000, 4000}).size(), kMaxBackgroundTiles);
    EXPECT_TRUE(PlaceBackground(spec, 0, 10, area).empty());
}

TEST(Background, GradientAnglesFollowCss)
{
    const auto down = LinearGradientPoints(180);
    EXPECT_NEAR(down.startY, 0, 1e-9);
    EXPECT_NEAR(down.endY, 1, 1e-9);
    EXPECT_NEAR(down.startX, 0.5, 1e-9);
    const auto right = LinearGradientPoints(90);
    EXPECT_NEAR(right.startX, 0, 1e-9);
    EXPECT_NEAR(right.endX, 1, 1e-9);
}

TEST(Background, BitmapHelpers)
{
    auto red = Solid(4, 4, 0xFFFF0000);
    EXPECT_EQ(AverageColor(red), (Color{255, 0, 0, 255}));
    auto half        = Solid(2, 1, 0xFF000000);
    half.pixels[1]   = 0xFFFFFFFF;
    const Color grey = AverageColor(half);
    EXPECT_NEAR(grey.r, 128, 1);

    const auto small = Downscale(Solid(1000, 500, 0xFF00FF00), 100);
    EXPECT_EQ(small.width, 100);
    EXPECT_EQ(small.height, 50);
    EXPECT_EQ(small.pixels[0], 0xFF00FF00u);

    // A blurred edge spreads; a flat colour stays flat.
    auto edge = Solid(40, 1, 0xFF000000);
    for (int x = 20; x < 40; ++x)
        edge.pixels[x] = 0xFFFFFFFF;
    BlurBitmap(edge, 6);
    const auto r = [&](int x) { return static_cast<int>((edge.pixels[x] >> 16) & 0xFF); };
    EXPECT_LT(r(0), 5);
    EXPECT_GT(r(39), 250);
    EXPECT_GT(r(19), 30);
    EXPECT_LT(r(20), 225);
    auto flat = Solid(8, 8, 0xFF336699);
    BlurBitmap(flat, 4);
    EXPECT_EQ(flat.pixels[27], 0xFF336699u);

    auto icon      = Solid(2, 1, 0x80FF0000);
    icon.pixels[1] = 0x00FFFFFF;
    TintBitmap(icon, Color{0, 0, 255, 255});
    EXPECT_EQ(icon.pixels[0], 0x800000FFu);
    EXPECT_EQ(icon.pixels[1] >> 24, 0u);
}

TEST(Background, AutoScrimReachesAA)
{
    const Color white = kWhite;
    // White text on a light picture needs a dark scrim.
    const double opacity = AutoScrimOpacity(Color{230, 230, 230, 255}, white, kBlack);
    EXPECT_GT(opacity, 0.3);
    EXPECT_LE(opacity, 1.0);
    const Color under =
        Composite(WithAlpha(kBlack, static_cast<std::uint8_t>(opacity * 255 + 0.5)), Color{230, 230, 230, 255});
    EXPECT_GE(ContrastRatio(white, under), kContrastAANormalText - 0.05);
    // Already readable: nothing.
    EXPECT_DOUBLE_EQ(AutoScrimOpacity(kBlack, white, kBlack), 0);
}

TEST(Background, ResolvesGradientColoursAndScrim)
{
    const auto theme = DarkTheme();
    std::vector<ValidationIssue> issues;
    auto spec = Read(R"({"background": {"kind": "gradient", "stops": ["#FFFFFF", "#EEEEEE"], "scrim": "auto",
                         "tint": "{textPrimary}@50", "tintOpacity": 0.5}})");
    auto bg   = ResolveBackground(spec, theme, nullptr, issues);
    ASSERT_TRUE(bg);
    ASSERT_EQ(bg->stops.size(), 2u);
    EXPECT_DOUBLE_EQ(bg->stops[1].offset, 1);
    EXPECT_GT(bg->scrim.a, 100) << "white text on white needs a dark scrim";
    EXPECT_EQ(bg->scrim.r, 0);
    EXPECT_GE(bg->textContrast, kContrastAANormalText - 0.05);
    EXPECT_NEAR(bg->tint.a, 64, 1) << "{textPrimary}@50 at tintOpacity 0.5";
    EXPECT_TRUE(issues.empty());

    // No scrim on a light background: a contrast warning that suggests "auto".
    spec.scrim = "none";
    issues.clear();
    ResolveBackground(spec, theme, nullptr, issues);
    EXPECT_TRUE(Has(issues, "\"auto\""));

    // A bad stop colour is reported and replaced, not fatal.
    spec.stops[0].color = "nonsense";
    issues.clear();
    EXPECT_TRUE(ResolveBackground(spec, theme, nullptr, issues));
    EXPECT_FALSE(issues.empty());
}

TEST(Background, ImagesAreCheckedAndBlurredOnce)
{
    const auto theme = DarkTheme();
    FakeProbe probe;
    probe.infos[L"C:\\bg.png"]  = {MediaType::Png, 1000, 2000, 1000, 1};
    probe.stills[L"C:\\bg.png"] = Solid(2000, 1000, 0xFF202020);
    std::vector<ValidationIssue> issues;

    BackgroundSpec spec;
    spec.kind   = BackgroundKind::Image;
    spec.source = "C:\\bg.png";
    auto sharp  = ResolveBackground(spec, theme, &probe, issues);
    ASSERT_TRUE(sharp);
    EXPECT_FALSE(sharp->still) << "sharp pictures are decoded by the UI";
    EXPECT_EQ(sharp->media.width, 2000);
    EXPECT_EQ(probe.stillCalls.back().second, 64) << "only a thumbnail for the average colour";

    spec.blur    = 10;
    auto blurred = ResolveBackground(spec, theme, &probe, issues);
    ASSERT_TRUE(blurred && blurred->still);
    EXPECT_EQ(blurred->still->width, 1280);
    EXPECT_TRUE(issues.empty());

    // Missing, wrong kind, too big: skipped with a warning.
    spec.source = "C:\\missing.png";
    EXPECT_FALSE(ResolveBackground(spec, theme, &probe, issues));
    EXPECT_TRUE(Has(issues, "couldn't be read"));
    probe.infos[L"C:\\clip.mp4"] = {MediaType::Mp4, 1000, 1920, 1080, 1};
    spec.source                  = "C:\\clip.mp4";
    issues.clear();
    EXPECT_FALSE(ResolveBackground(spec, theme, &probe, issues));
    EXPECT_TRUE(Has(issues, "video"));
    // No probe (previews): pictures are left out quietly.
    issues.clear();
    EXPECT_FALSE(ResolveBackground(spec, theme, nullptr, issues));
    EXPECT_TRUE(issues.empty());
}

TEST(Background, VideosGetAStillFromThePosterOrFirstFrame)
{
    const auto theme = DarkTheme();
    FakeProbe probe;
    probe.infos[L"C:\\clip.mp4"]    = {MediaType::Mp4, 1000, 3840, 2160, 1};
    probe.stills[L"C:\\clip.mp4"]   = Solid(1024, 576, 0xFF000080);
    probe.infos[L"C:\\poster.jpg"]  = {MediaType::Jpeg, 1000, 1920, 1080, 1};
    probe.stills[L"C:\\poster.jpg"] = Solid(1920, 1080, 0xFF800000);
    std::vector<ValidationIssue> issues;
    BackgroundSpec spec;
    spec.kind   = BackgroundKind::Video;
    spec.source = "C:\\clip.mp4";
    auto video  = ResolveBackground(spec, theme, &probe, issues);
    ASSERT_TRUE(video && video->still);
    EXPECT_EQ(video->still->pixels[0], 0xFF000080u) << "the first frame";

    spec.poster = "C:\\poster.jpg";
    spec.blur   = 5;
    video       = ResolveBackground(spec, theme, &probe, issues);
    ASSERT_TRUE(video && video->still);
    EXPECT_EQ(video->still->pixels[0], 0xFF800000u) << "the poster wins";
    EXPECT_TRUE(Has(issues, "not videos")) << "blur on a video is reported, not ignored";
}

TEST(Background, AnimatedImagesAndHighContrast)
{
    auto theme = DarkTheme();
    FakeProbe probe;
    probe.infos[L"C:\\a.gif"] = {MediaType::Gif, 1000, 100, 100, 12};
    std::vector<ValidationIssue> issues;
    BackgroundSpec spec;
    spec.kind   = BackgroundKind::AnimatedImage;
    spec.source = "C:\\a.gif";
    auto bg     = ResolveBackground(spec, theme, &probe, issues);
    ASSERT_TRUE(bg);
    EXPECT_TRUE(bg->animated);
    spec.kind = BackgroundKind::Image;
    EXPECT_FALSE(ResolveBackground(spec, theme, &probe, issues)->animated) << "image shows the first frame";

    theme.highContrast = true;
    EXPECT_FALSE(ResolveBackground(spec, theme, &probe, issues)) << "high contrast draws no background";
}

TEST(Background, PlaybackRules)
{
    EXPECT_TRUE(BackgroundMayAnimate(false, false, false));
    EXPECT_FALSE(BackgroundMayAnimate(true, false, false));
    EXPECT_FALSE(BackgroundMayAnimate(false, true, false));
    EXPECT_FALSE(BackgroundMayAnimate(false, false, true));
}

TEST(Background, AssetPaths)
{
    AssetBase base{L"C:\\Settings\\packages\\com.example\\themes", L"C:\\Settings\\packages\\com.example"};
    std::string error;
    EXPECT_EQ(ResolveAssetPath("asset:images/bg.png", base, &error)->wstring(),
              L"C:\\Settings\\packages\\com.example\\assets\\images\\bg.png");
    EXPECT_EQ(ResolveAssetPath("bg.png", base, &error)->wstring(),
              L"C:\\Settings\\packages\\com.example\\themes\\bg.png");
    EXPECT_EQ(ResolveAssetPath("D:\\pics\\x.png", base, &error)->wstring(), L"D:\\pics\\x.png");
    EXPECT_FALSE(ResolveAssetPath("asset:../../secret.txt", base, &error));
    EXPECT_FALSE(ResolveAssetPath("asset:", base, &error));
    EXPECT_FALSE(ResolveAssetPath("https://x/y.png", base, &error));
    EXPECT_FALSE(ResolveAssetPath("asset:a.png", AssetBase{L"C:\\Settings\\themes", {}}, &error));
    EXPECT_FALSE(ResolveAssetPath("a.png", AssetBase{}, &error)) << "built-ins can't refer to files";
}

TEST(Background, FileReferencesAreFoundAndMadeAbsolute)
{
    auto doc        = Parse(R"({"background": {"kind": "video", "source": "clip.mp4", "poster": "asset:p.jpg"},
        "backdrop": {"image": "old.png"},
        "card": {"template": {"type": "stack", "children": [{"type": "image", "source": "logo.png"}]}},
        "panel": {"template": {"root": {"type": "stack", "children": [{"type": "image", "source": "p.png"}]}}}})");
    const auto refs = FileReferences(doc);
    EXPECT_EQ(refs.size(), 5u);
    std::vector<ValidationIssue> issues;
    AbsolutizeFileReferences(doc, AssetBase{L"C:\\S\\themes", {}}, issues, "themes/x.json");
    EXPECT_EQ(doc["background"]["source"], "C:\\S\\themes\\clip.mp4");
    EXPECT_EQ(doc["background"]["poster"], "") << "asset: outside a package is refused";
    EXPECT_EQ(doc["card"]["template"]["children"][0]["source"], "C:\\S\\themes\\logo.png");
    EXPECT_EQ(doc["panel"]["template"]["root"]["children"][0]["source"], "C:\\S\\themes\\p.png");
    EXPECT_EQ(issues.size(), 1u);
}

TEST(Background, LayoutsCanBringTheirOwn)
{
    std::vector<ValidationIssue> issues;
    const auto layout = ParseLayout(Parse(R"({"background": {"kind": "none"}, "card": {"iconSize": 40}})"), &issues);
    EXPECT_TRUE(issues.empty());
    ASSERT_TRUE(layout.background);
    EXPECT_EQ(layout.background->kind, BackgroundKind::None);
    EXPECT_DOUBLE_EQ(layout.card.iconSize, 40);
    const auto again = ParseLayout(LayoutToJson(layout));
    ASSERT_TRUE(again.background);
    EXPECT_DOUBLE_EQ(again.card.iconSize, 40);
    EXPECT_FALSE(ParseLayout(Json::object()).background) << "no override: the theme's";

    ResolvedTheme theme              = DarkTheme();
    theme.background                 = std::make_shared<ResolvedBackground>();
    theme.layoutBackgrounds["plain"] = nullptr;
    EXPECT_EQ(theme.BackgroundFor("grid"), theme.background.get());
    EXPECT_EQ(theme.BackgroundFor("plain"), nullptr);
}

TEST(Effects, ShadowsAreCutOutUnderTheCard)
{
    const auto shadow = MakeShadow(8, 8, 2, Color{0, 0, 0, 200});
    const auto& b     = shadow.bitmap;
    ASSERT_FALSE(b.Empty());
    EXPECT_DOUBLE_EQ(shadow.bottom, shadow.top + 2) << "the drop is baked in below";
    const auto alpha = [&](double x, double y)
    { return b.pixels[static_cast<std::size_t>(y) * b.width + static_cast<std::size_t>(x)] >> 24; };
    // Inside the card: nothing. Just outside its bottom edge: shadow. Far corner: fades out.
    EXPECT_EQ(alpha(b.width / 2.0, b.height / 2.0), 0u);
    EXPECT_GT(alpha(b.width / 2.0, b.height - shadow.bottom + 1), 30u);
    EXPECT_LT(alpha(0, 0), 5u);
    // The nine-grid's middle is a real (transparent) strip.
    EXPECT_GT(b.width - shadow.gridLeft - shadow.gridRight, 0);
    EXPECT_GT(b.height - shadow.gridTop - shadow.gridBottom, 0);
    EXPECT_FALSE(CardShadow(0).Visible());
    EXPECT_DOUBLE_EQ(CardShadow(16).blur, 8);
    EXPECT_DOUBLE_EQ(CardShadow(16).offsetY, 2);
    EXPECT_DOUBLE_EQ(SelectionGlow(0).offsetY, 0);
}

TEST(Effects, StifferSpringsAreFaster)
{
    EXPECT_LT(SelectionSpring(1000).periodMs, SelectionSpring(100).periodMs);
    EXPECT_NEAR(SelectionSpring(300).periodMs, 362.8, 1);
    EXPECT_GE(SelectionSpring(1e9).periodMs, 20);
}

TEST(Glide, ArrivesWithoutOvershootingAtAnyFrameRate)
{
    for (const double frame : {4.0, 16.7, 33.0})
    {
        Glide glide;
        glide.MoveTo(1);
        double last = 0, elapsed = 0;
        while (glide.Step(frame, 240))
        {
            EXPECT_GE(glide.Position(), last);
            EXPECT_LE(glide.Position(), 1.0);
            last = glide.Position();
            elapsed += frame;
            ASSERT_LT(elapsed, 1000);
        }
        EXPECT_EQ(glide.Position(), 1.0);
        EXPECT_LT(elapsed, 400);
    }
}

TEST(Glide, ANewTargetKeepsTheSpeed)
{
    Glide glide;
    glide.MoveTo(1);
    glide.Step(16, 240);
    glide.Step(16, 240);
    const double before = glide.Position();
    glide.Step(16, 240);
    const double pace = glide.Position() - before;
    const double here = glide.Position();
    glide.MoveTo(2);
    glide.Step(16, 240);
    EXPECT_GE(glide.Position() - here, pace * 0.9) << "no stop in the middle of a run";
    const double held = glide.Position();
    glide.MoveTo(20);
    EXPECT_EQ(glide.Position(), held) << "a new target never moves the cards by itself";
}

TEST(Glide, KeepsUpWithAHeldKeyWithoutLeaping)
{
    Glide glide;
    double last = 0;
    for (int press = 1; press <= 60; ++press) // Windows' fastest key repeat, about 30 a second
    {
        glide.MoveTo(press);
        for (int frame = 0; frame < 2; ++frame)
        {
            glide.Step(16.7, 240);
            EXPECT_LT(glide.Position() - last, 0.75) << press;
            last = glide.Position();
        }
        EXPECT_LT(press - glide.Position(), 3) << press;
    }
}
