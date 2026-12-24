#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "AltTabPlus.Settings/Json.h"
#include "AltTabPlus.Settings/SettingsRegistry.h"
#include "Color.h"
#include "Layout.h"

namespace AltTabPlus::Customization
{
    class JsonReader;
    struct ResolvedTheme;

    // The background layer: drawn between the Mica/Acrylic
    // backdrop and the cards. Described by a theme's `background`, optionally replaced by a
    // layout's. Pure data and maths here; the files are read through IMediaProbe.
    enum class BackgroundKind
    {
        None,
        Image,
        AnimatedImage,
        Video,
        Gradient,
    };

    enum class BackgroundFit
    {
        Fill,    // cover the area, cropping what doesn't fit
        Fit,     // all of it, leaving bands
        Tile,    // repeat at its own size
        Center,  // its own size, centred (or aligned)
        Stretch, // the area exactly, ignoring the aspect ratio
    };

    struct GradientStop
    {
        std::string color; // colour spec, as in theme colours ("system:accent", "{token}@NN")
        double offset                              = -1; // 0–1; -1 spreads the stops evenly
        bool operator==(const GradientStop&) const = default;
    };

    // A rectangle in fractions (0–1) of the media.
    struct FractionRect
    {
        double x = 0, y = 0, width = 1, height = 1;
        bool operator==(const FractionRect&) const = default;
    };

    struct BackgroundSpec
    {
        BackgroundKind kind = BackgroundKind::None;
        // A file: absolute once the catalogue has read it (relative paths are relative to the theme
        // or layout file; "asset:<path>" is a package's assets folder). Never a URL.
        std::string source;
        std::string poster;  // video: the still shown when it can't play (reduced motion, no codec)
        bool radial = false; // gradient: linear or radial
        std::vector<GradientStop> stops;
        double angle      = 180; // linear gradient direction, CSS-style degrees (0 = upwards, 90 = to the right)
        BackgroundFit fit = BackgroundFit::Fill;
        double alignX     = 0.5; // 0 = left, 1 = right (from "alignment")
        double alignY     = 0.5;
        FractionRect crop;
        double scale        = 1;
        double opacity      = 1;
        double blur         = 0; // Gaussian blur radius in image pixels (still images and gradients)
        std::string tint    = "transparent";
        double tintOpacity  = 0;
        std::string scrim   = "none"; // "none", "auto" or a colour spec
        double scrimOpacity = 0.4;    // for a colour scrim
        bool loop           = true;
        double playbackRate = 1;

        bool operator==(const BackgroundSpec&) const = default;
    };

    // `background` objects in themes and layouts. Reads `json[key]` if present (`out` keeps its
    // defaults otherwise); `path` is the object's JSON pointer for issues.
    bool ParseBackground(const Settings::Json& object, std::string_view key, const std::string& parentPath,
                         JsonReader& read, BackgroundSpec& out);
    Settings::Json BackgroundToJson(const BackgroundSpec& spec);
    std::string_view BackgroundKindName(BackgroundKind kind) noexcept;

    // The JSON pointers of the fields that name files, under a `background` object.
    inline constexpr std::string_view kBackgroundFileFields[] = {"source", "poster"};

    // ---- Media --------------------------------------------------------------------------------

    enum class MediaType
    {
        Unknown,
        Png,
        Jpeg,
        Bmp,
        Gif,
        WebP,
        Ico,
        Mp4, // ISO base media (MP4, MOV, M4V)
        WebM,
    };

    // By content, never by extension (packages allow only these).
    MediaType SniffMedia(std::span<const std::uint8_t> header) noexcept;
    bool IsImageType(MediaType type) noexcept;
    bool IsVideoType(MediaType type) noexcept;
    std::string_view MediaTypeName(MediaType type) noexcept;

    struct MediaInfo
    {
        MediaType type         = MediaType::Unknown;
        std::uint64_t fileSize = 0;
        int width              = 0; // pixels; 0 when unknown
        int height             = 0;
        int frames             = 1; // images: frame count (animated GIF/WebP/APNG)
    };

    // Limits, checked when a background loads.
    inline constexpr std::uint64_t kMaxMediaFileBytes    = 50ull * 1024 * 1024;
    inline constexpr std::uint64_t kMaxDecodedImageBytes = 64ull * 1024 * 1024;
    inline constexpr int kMaxVideoWidth                  = 4096;
    inline constexpr int kMaxVideoHeight                 = 2160;
    inline constexpr int kMaxAnimationFrames             = 300;

    // Why this media can't be used as `kind`, or nullopt when it can.
    std::optional<std::string> CheckMedia(const MediaInfo& info, BackgroundKind kind);

    // Straight (not premultiplied) 0xAARRGGBB pixels, rows top to bottom.
    struct Bitmap
    {
        int width  = 0;
        int height = 0;
        std::vector<std::uint32_t> pixels;
        bool Empty() const noexcept { return width <= 0 || height <= 0 || pixels.empty(); }
    };

    // Reads media files. The Win32 version (Engine/MediaProbe.h) uses WIC and the shell; tests
    // use a fake. Called on the engine thread when the appearance loads, never while drawing.
    class IMediaProbe
    {
    public:
        virtual ~IMediaProbe()                                                    = default;
        virtual std::optional<MediaInfo> Probe(const std::filesystem::path& file) = 0;
        // The first frame (a video's thumbnail frame), scaled to fit `maxEdge` pixels.
        virtual std::optional<Bitmap> Still(const std::filesystem::path& file, int maxEdge) = 0;
    };

    Color AverageColor(const Bitmap& bitmap) noexcept;
    // An approximate Gaussian blur (three box passes); alpha is blurred too.
    void BlurBitmap(Bitmap& bitmap, double radius);
    // `bitmap` scaled down (box filter) so neither side is over `maxEdge`; unchanged if it fits.
    Bitmap Downscale(const Bitmap& bitmap, int maxEdge);
    // Every pixel set to `color`, keeping its alpha (an icon in one colour: iconStyle "monochrome").
    void TintBitmap(Bitmap& bitmap, Color color) noexcept;

    // The least opacity (0–1) of `scrim` over `background` that keeps `text` at WCAG AA
    // (4.5:1); 1 when even that isn't enough.
    double AutoScrimOpacity(Color background, Color text, Color scrim) noexcept;

    // ---- Resolved -----------------------------------------------------------------------------

    struct ResolvedBackground
    {
        BackgroundKind kind = BackgroundKind::None;
        BackgroundSpec spec;
        std::filesystem::path file;   // image or video
        std::filesystem::path poster; // video still, if given
        MediaInfo media;
        bool animated = false; // an image with more than one frame, shown as animatedImage
        struct Stop
        {
            Color color;
            double offset = 0;
        };
        std::vector<Stop> stops; // gradient, offsets filled in and sorted
        Color tint{0, 0, 0, 0};  // tintOpacity applied
        Color scrim{0, 0, 0, 0}; // final colour and opacity ("auto" worked out)
        // The still to draw instead of decoding the file in the UI: a blurred image, or a video's
        // poster or first frame (for reduced motion, battery saver, Remote Desktop, snapshots and a
        // missing codec). Null when the UI should decode `file` itself.
        std::shared_ptr<const Bitmap> still;
        double textContrast = 0; // textPrimary on the background and scrim (0: not measured)
    };

    // Resolves colours and checks the media. Problems are reported at `path` ("/background") and
    // the background is skipped (null) rather than drawn broken. `probe` may be null (no files
    // read: image and video backgrounds are skipped quietly, for previews).
    std::shared_ptr<const ResolvedBackground> ResolveBackground(const BackgroundSpec& spec, const ResolvedTheme& theme,
                                                                IMediaProbe* probe,
                                                                std::vector<Settings::ValidationIssue>& issues,
                                                                const std::string& path = "/background");

    // Where to draw it: each tile is the whole media placed at `image`, shown only inside `clip`
    // (both in the area's coordinates). Fit/fill/stretch/center give one tile.
    struct BackgroundTile
    {
        Rect image;
        Rect clip;
    };
    inline constexpr std::size_t kMaxBackgroundTiles = 400;
    std::vector<BackgroundTile> PlaceBackground(const BackgroundSpec& spec, double mediaWidth, double mediaHeight,
                                                const Rect& area);

    // Linear gradient end points in the area's 0–1 box, for a CSS-style angle.
    struct GradientPoints
    {
        double startX, startY, endX, endY;
    };
    GradientPoints LinearGradientPoints(double angleDegrees) noexcept;

    // Whether a video or animated image may move now; otherwise its still is shown.
    bool BackgroundMayAnimate(bool reducedMotion, bool batterySaver, bool remoteSession) noexcept;

    // ---- Files --------------------------------------------------------------------------------

    // How a file reference in a theme or layout is read: relative to the file's own folder, or
    // "asset:<path>" in the package the file came from. Absolute paths are kept; URLs refused.
    struct AssetBase
    {
        std::filesystem::path fileFolder;    // the theme or layout file's folder (empty: built-in)
        std::filesystem::path packageFolder; // packages/<id> when the file is from a package
    };
    std::optional<std::filesystem::path> ResolveAssetPath(std::string_view reference, const AssetBase& base,
                                                          std::string* error);
    // Every file reference in a theme or layout document (background, legacy backdrop image,
    // template image elements), as JSON pointers to string values.
    std::vector<std::string> FileReferences(const Settings::Json& document);
    // Rewrites every file reference to an absolute path (ResolveAssetPath); bad ones are reported
    // and cleared so the loader skips them.
    void AbsolutizeFileReferences(Settings::Json& document, const AssetBase& base,
                                  std::vector<Settings::ValidationIssue>& issues, std::string_view fileLabel);
}
