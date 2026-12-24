#include "Background.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

#include "AltTabPlus.Common/StringConvert.h"
#include "JsonReader.h"
#include "Theme.h"

namespace AltTabPlus::Customization
{
    namespace
    {
        using Severity = Settings::ValidationIssue::Severity;
        using Json     = Settings::Json;

        struct AlignmentName
        {
            std::string_view name;
            double x, y;
        };
        constexpr AlignmentName kAlignments[] = {
            {"center", 0.5, 0.5}, {"top", 0.5, 0},    {"bottom", 0.5, 1},   {"left", 0, 0.5},      {"right", 1, 0.5},
            {"topLeft", 0, 0},    {"topRight", 1, 0}, {"bottomLeft", 0, 1}, {"bottomRight", 1, 1},
        };

        std::string_view AlignmentOf(double x, double y)
        {
            for (const auto& a : kAlignments)
            {
                if (a.x == x && a.y == y)
                    return a.name;
            }
            return "center";
        }

        std::string_view FitName(BackgroundFit fit)
        {
            switch (fit)
            {
            case BackgroundFit::Fit:     return "fit";
            case BackgroundFit::Tile:    return "tile";
            case BackgroundFit::Center:  return "center";
            case BackgroundFit::Stretch: return "stretch";
            default:                     return "fill";
            }
        }

        std::uint8_t Channel(std::uint32_t pixel, int shift)
        {
            return static_cast<std::uint8_t>((pixel >> shift) & 0xFF);
        }

        // One horizontal then vertical box pass of half-width `r` over premultiplied channels.
        void BoxPass(std::vector<float>& data, int width, int height, int r, std::vector<float>& scratch)
        {
            const float scale = 1.0f / static_cast<float>(2 * r + 1);
            scratch.resize(data.size());
            // Horizontal: edges clamp to the outermost pixel.
            for (int y = 0; y < height; ++y)
            {
                const float* row = data.data() + static_cast<std::size_t>(y) * width * 4;
                float* out       = scratch.data() + static_cast<std::size_t>(y) * width * 4;
                for (int c = 0; c < 4; ++c)
                {
                    float sum = 0;
                    for (int i = -r; i <= r; ++i)
                        sum += row[std::clamp(i, 0, width - 1) * 4 + c];
                    for (int x = 0; x < width; ++x)
                    {
                        out[x * 4 + c] = sum * scale;
                        sum += row[std::min(x + r + 1, width - 1) * 4 + c] - row[std::max(x - r, 0) * 4 + c];
                    }
                }
            }
            // Vertical.
            for (int x = 0; x < width; ++x)
            {
                for (int c = 0; c < 4; ++c)
                {
                    const auto at = [&](int y) { return scratch[(static_cast<std::size_t>(y) * width + x) * 4 + c]; };
                    float sum     = 0;
                    for (int i = -r; i <= r; ++i)
                        sum += at(std::clamp(i, 0, height - 1));
                    for (int y = 0; y < height; ++y)
                    {
                        data[(static_cast<std::size_t>(y) * width + x) * 4 + c] = sum * scale;
                        sum += at(std::min(y + r + 1, height - 1)) - at(std::max(y - r, 0));
                    }
                }
            }
        }
    }

    // ---- Parsing ------------------------------------------------------------------------------

    std::string_view BackgroundKindName(BackgroundKind kind) noexcept
    {
        switch (kind)
        {
        case BackgroundKind::Image:         return "image";
        case BackgroundKind::AnimatedImage: return "animatedImage";
        case BackgroundKind::Video:         return "video";
        case BackgroundKind::Gradient:      return "gradient";
        default:                            return "none";
        }
    }

    bool ParseBackground(const Json& object, std::string_view key, const std::string& parentPath, JsonReader& read,
                         BackgroundSpec& out)
    {
        const Json* b = read.Object(object, key, parentPath);
        if (!b)
            return false;
        const std::string p = JsonReader::Child(parentPath, key);
        read.CheckKnownKeys(*b, p,
                            {"kind", "source", "poster", "gradient", "stops", "angle", "fit", "alignment", "crop",
                             "scale", "opacity", "blur", "tint", "tintOpacity", "scrim", "scrimOpacity", "loop",
                             "playbackRate", "muted"});
        read.Enum(*b, "kind", p, out.kind,
                  {{"none", BackgroundKind::None},
                   {"image", BackgroundKind::Image},
                   {"animatedImage", BackgroundKind::AnimatedImage},
                   {"video", BackgroundKind::Video},
                   {"gradient", BackgroundKind::Gradient}});
        read.String(*b, "source", p, out.source);
        read.Describe(p + "/source",
                      Json{{"description", "The image or video: a path relative to this file, or \"asset:<path>\" "
                                           "inside a package. Never a URL."}});
        read.String(*b, "poster", p, out.poster);
        read.Describe(p + "/poster", Json{{"description", "Video only: the still shown when the video can't play."}});
        std::string gradient = out.radial ? "radial" : "linear";
        read.Describe(p + "/gradient", Json{{"enum", {"linear", "radial"}}});
        if (read.String(*b, "gradient", p, gradient))
        {
            if (gradient == "linear" || gradient == "radial")
                out.radial = gradient == "radial";
            else
                read.Error(p + "/gradient", "use \"linear\" or \"radial\"");
        }
        read.Describe(p + "/stops", Json::parse(R"({"type": "array", "minItems": 2, "maxItems": 8,
            "description": "2-8 colours, each a colour spec or {\"color\": spec, \"offset\": 0-1}",
            "items": {"anyOf": [{"type": "string"}, {"type": "object", "required": ["color"],
                "additionalProperties": false, "properties": {"color": {"type": "string"},
                "offset": {"type": "number", "minimum": 0, "maximum": 1}}}]}})"));
        if (const auto stops = b->find("stops"); stops != b->end())
        {
            if (!stops->is_array() || stops->size() < 2 || stops->size() > 8)
            {
                read.Error(p + "/stops", "use 2–8 colours");
            }
            else
            {
                out.stops.clear();
                for (std::size_t i = 0; i < stops->size(); ++i)
                {
                    const Json& stop     = (*stops)[i];
                    const std::string sp = p + "/stops/" + std::to_string(i);
                    GradientStop parsed;
                    if (stop.is_string())
                    {
                        parsed.color = stop.get<std::string>();
                    }
                    else if (stop.is_object() && stop.contains("color") && stop["color"].is_string())
                    {
                        parsed.color = stop["color"].get<std::string>();
                        if (const auto offset = stop.find("offset"); offset != stop.end())
                        {
                            if (offset->is_number() && offset->get<double>() >= 0 && offset->get<double>() <= 1)
                                parsed.offset = offset->get<double>();
                            else
                                read.Error(sp + "/offset", "use a number from 0 to 1");
                        }
                    }
                    else
                    {
                        read.Error(sp, "use a colour, or {\"color\": ..., \"offset\": 0–1}");
                        continue;
                    }
                    out.stops.push_back(std::move(parsed));
                }
            }
        }
        read.Number(*b, "angle", p, out.angle, -360, 360);
        read.Enum(*b, "fit", p, out.fit,
                  {{"fill", BackgroundFit::Fill},
                   {"fit", BackgroundFit::Fit},
                   {"tile", BackgroundFit::Tile},
                   {"center", BackgroundFit::Center},
                   {"stretch", BackgroundFit::Stretch}});
        {
            Json names = Json::array();
            for (const auto& a : kAlignments)
                names.push_back(std::string(a.name));
            read.Describe(p + "/alignment", Json{{"enum", names}});
            std::string alignment;
            if (read.String(*b, "alignment", p, alignment))
            {
                const auto found = std::find_if(std::begin(kAlignments), std::end(kAlignments),
                                                [&](const AlignmentName& a) { return a.name == alignment; });
                if (found != std::end(kAlignments))
                {
                    out.alignX = found->x;
                    out.alignY = found->y;
                }
                else
                {
                    read.Error(p + "/alignment", "use center, top, bottom, left, right or a corner like topLeft");
                }
            }
        }
        if (const Json* crop = read.Object(*b, "crop", p))
        {
            const std::string cp = p + "/crop";
            read.CheckKnownKeys(*crop, cp, {"x", "y", "width", "height"});
            FractionRect rect = out.crop;
            read.Number(*crop, "x", cp, rect.x, 0, 1);
            read.Number(*crop, "y", cp, rect.y, 0, 1);
            read.Number(*crop, "width", cp, rect.width, 0.01, 1);
            read.Number(*crop, "height", cp, rect.height, 0.01, 1);
            if (rect.x + rect.width > 1.0001 || rect.y + rect.height > 1.0001)
                read.Error(cp, "the crop has to stay inside the picture (x + width and y + height at most 1)");
            else
                out.crop = rect;
        }
        read.Number(*b, "scale", p, out.scale, 0.05, 20);
        read.Number(*b, "opacity", p, out.opacity, 0, 1);
        read.Number(*b, "blur", p, out.blur, 0, 100);
        read.Describe(p + "/blur", Json{{"description", "Blur radius in pixels, for still pictures (applied once when "
                                                        "the theme loads; not to videos or animations)."}});
        read.String(*b, "tint", p, out.tint);
        read.Number(*b, "tintOpacity", p, out.tintOpacity, 0, 1);
        read.String(*b, "scrim", p, out.scrim);
        read.Describe(p + "/scrim",
                      Json{{"description", "\"none\", \"auto\" (keeps textPrimary readable, WCAG AA) or a colour "
                                           "drawn over the background at scrimOpacity"}});
        read.Number(*b, "scrimOpacity", p, out.scrimOpacity, 0, 1);
        read.Bool(*b, "loop", p, out.loop);
        read.Number(*b, "playbackRate", p, out.playbackRate, 0.25, 4);
        bool muted = true;
        if (read.Bool(*b, "muted", p, muted) && !muted)
            read.Warning(p + "/muted", "Backgrounds are always muted; there is no sound option");
        read.Describe(p + "/muted", Json{{"const", true}, {"description", "Always true: backgrounds have no sound."}});

        if (out.source.find("://") != std::string::npos || out.poster.find("://") != std::string::npos)
        {
            read.Error(p + "/source", "Backgrounds can't come from the internet; use a file or a package asset");
            out.source.clear();
            out.poster.clear();
        }
        if (out.kind == BackgroundKind::Gradient && out.stops.size() < 2 && !read.RecordingSchema())
            read.Error(p + "/stops", "A gradient needs 2–8 colours");
        return true;
    }

    Json BackgroundToJson(const BackgroundSpec& spec)
    {
        Json json = {{"kind", std::string(BackgroundKindName(spec.kind))}};
        if (!spec.source.empty())
            json["source"] = spec.source;
        if (!spec.poster.empty())
            json["poster"] = spec.poster;
        if (spec.kind == BackgroundKind::Gradient)
        {
            json["gradient"] = spec.radial ? "radial" : "linear";
            Json stops       = Json::array();
            for (const auto& stop : spec.stops)
            {
                if (stop.offset < 0)
                    stops.push_back(stop.color);
                else
                    stops.push_back({{"color", stop.color}, {"offset", stop.offset}});
            }
            json["stops"] = stops;
            json["angle"] = spec.angle;
        }
        json["fit"]       = std::string(FitName(spec.fit));
        json["alignment"] = std::string(AlignmentOf(spec.alignX, spec.alignY));
        if (spec.crop != FractionRect{})
            json["crop"] = {
                {"x", spec.crop.x}, {"y", spec.crop.y}, {"width", spec.crop.width}, {"height", spec.crop.height}};
        json["scale"]        = spec.scale;
        json["opacity"]      = spec.opacity;
        json["blur"]         = spec.blur;
        json["tint"]         = spec.tint;
        json["tintOpacity"]  = spec.tintOpacity;
        json["scrim"]        = spec.scrim;
        json["scrimOpacity"] = spec.scrimOpacity;
        json["loop"]         = spec.loop;
        json["playbackRate"] = spec.playbackRate;
        return json;
    }

    // ---- Media --------------------------------------------------------------------------------

    MediaType SniffMedia(std::span<const std::uint8_t> h) noexcept
    {
        const auto starts = [&](std::initializer_list<int> bytes, std::size_t at = 0)
        {
            if (h.size() < at + bytes.size())
                return false;
            std::size_t i = at;
            for (const int b : bytes)
            {
                if (h[i++] != static_cast<std::uint8_t>(b))
                    return false;
            }
            return true;
        };
        if (starts({0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A}))
            return MediaType::Png;
        if (starts({0xFF, 0xD8, 0xFF}))
            return MediaType::Jpeg;
        if (starts({'G', 'I', 'F', '8'}) && h.size() >= 6 && (h[4] == '7' || h[4] == '9') && h[5] == 'a')
            return MediaType::Gif;
        if (starts({'R', 'I', 'F', 'F'}) && starts({'W', 'E', 'B', 'P'}, 8))
            return MediaType::WebP;
        if (starts({'B', 'M'}) && h.size() >= 18)
        {
            // BITMAPFILEHEADER, then a DIB header whose size is one of the known ones.
            const std::uint32_t dib = h[14] | (h[15] << 8) | (h[16] << 16) | (static_cast<std::uint32_t>(h[17]) << 24);
            if (dib == 12 || dib == 40 || dib == 52 || dib == 56 || dib == 108 || dib == 124)
                return MediaType::Bmp;
        }
        if (starts({0, 0, 1, 0}) && h.size() >= 6 && (h[4] | h[5]) != 0)
            return MediaType::Ico;
        if (starts({'f', 't', 'y', 'p'}, 4))
            return MediaType::Mp4;
        if (starts({0x1A, 0x45, 0xDF, 0xA3}))
            return MediaType::WebM;
        return MediaType::Unknown;
    }

    bool IsImageType(MediaType type) noexcept
    {
        switch (type)
        {
        case MediaType::Png:
        case MediaType::Jpeg:
        case MediaType::Bmp:
        case MediaType::Gif:
        case MediaType::WebP:
        case MediaType::Ico:  return true;
        default:              return false;
        }
    }

    bool IsVideoType(MediaType type) noexcept
    {
        return type == MediaType::Mp4 || type == MediaType::WebM;
    }

    std::string_view MediaTypeName(MediaType type) noexcept
    {
        switch (type)
        {
        case MediaType::Png:  return "PNG";
        case MediaType::Jpeg: return "JPEG";
        case MediaType::Bmp:  return "BMP";
        case MediaType::Gif:  return "GIF";
        case MediaType::WebP: return "WebP";
        case MediaType::Ico:  return "icon";
        case MediaType::Mp4:  return "MP4";
        case MediaType::WebM: return "WebM";
        default:              return "unknown";
        }
    }

    std::optional<std::string> CheckMedia(const MediaInfo& info, BackgroundKind kind)
    {
        if (info.type == MediaType::Unknown)
            return "isn't a picture or video this app can show (PNG, JPEG, BMP, GIF, WebP, MP4, WebM)";
        if (info.fileSize > kMaxMediaFileBytes)
            return std::format("is {} MB; backgrounds can be at most {} MB", (info.fileSize + (1 << 20) - 1) >> 20,
                               kMaxMediaFileBytes >> 20);
        const bool video = IsVideoType(info.type);
        if (kind == BackgroundKind::Video && !video)
            return std::format("is a {} picture, not a video; use \"kind\": \"image\"", MediaTypeName(info.type));
        if ((kind == BackgroundKind::Image || kind == BackgroundKind::AnimatedImage) && video)
            return std::format("is a {} video; use \"kind\": \"video\"", MediaTypeName(info.type));
        if (video)
        {
            if (info.width > kMaxVideoWidth || info.height > kMaxVideoHeight)
                return std::format("is {}×{}; videos can be at most 4K ({}×{})", info.width, info.height,
                                   kMaxVideoWidth, kMaxVideoHeight);
            return std::nullopt;
        }
        if (info.width <= 0 || info.height <= 0)
            return "couldn't be decoded";
        const std::uint64_t decoded =
            static_cast<std::uint64_t>(info.width) * static_cast<std::uint64_t>(info.height) * 4;
        if (decoded > kMaxDecodedImageBytes)
            return std::format("is {}×{} ({} MB decoded); pictures can be at most {} MB decoded", info.width,
                               info.height, decoded >> 20, kMaxDecodedImageBytes >> 20);
        if (info.frames > kMaxAnimationFrames)
            return std::format("has {} frames; animations can have at most {}", info.frames, kMaxAnimationFrames);
        return std::nullopt;
    }

    Color AverageColor(const Bitmap& bitmap) noexcept
    {
        if (bitmap.Empty())
            return Color{128, 128, 128, 255};
        double r = 0, g = 0, b = 0, a = 0;
        for (const std::uint32_t p : bitmap.pixels)
        {
            const double alpha = Channel(p, 24) / 255.0;
            r += Channel(p, 16) * alpha;
            g += Channel(p, 8) * alpha;
            b += Channel(p, 0) * alpha;
            a += alpha;
        }
        if (a <= 0)
            return Color{0, 0, 0, 0};
        const auto c = [&](double v) { return static_cast<std::uint8_t>(std::clamp(std::lround(v / a), 0l, 255l)); };
        return Color{c(r), c(g), c(b),
                     static_cast<std::uint8_t>(std::lround(255.0 * a / static_cast<double>(bitmap.pixels.size())))};
    }

    void BlurBitmap(Bitmap& bitmap, double radius)
    {
        if (bitmap.Empty() || radius < 0.5)
            return;
        // Three box blurs of width w approximate a Gaussian with sigma ≈ radius / 2.
        const double sigma = radius / 2.0;
        const int r        = std::max(1, static_cast<int>(std::lround((std::sqrt(4 * sigma * sigma + 1) - 1) / 2)));
        const std::size_t count = bitmap.pixels.size();
        std::vector<float> data(count * 4);
        for (std::size_t i = 0; i < count; ++i)
        {
            const std::uint32_t p = bitmap.pixels[i];
            const float a         = Channel(p, 24) / 255.0f;
            data[i * 4 + 0]       = Channel(p, 16) * a;
            data[i * 4 + 1]       = Channel(p, 8) * a;
            data[i * 4 + 2]       = Channel(p, 0) * a;
            data[i * 4 + 3]       = a * 255.0f;
        }
        std::vector<float> scratch;
        for (int pass = 0; pass < 3; ++pass)
            BoxPass(data, bitmap.width, bitmap.height, r, scratch);
        for (std::size_t i = 0; i < count; ++i)
        {
            const float a255 = data[i * 4 + 3];
            const float a    = a255 / 255.0f;
            const auto c     = [&](float v)
            { return static_cast<std::uint32_t>(std::clamp(a > 0 ? v / a : 0.0f, 0.0f, 255.0f) + 0.5f); };
            const std::uint32_t alpha = static_cast<std::uint32_t>(std::clamp(a255, 0.0f, 255.0f) + 0.5f);
            bitmap.pixels[i] = (alpha << 24) | (c(data[i * 4]) << 16) | (c(data[i * 4 + 1]) << 8) | c(data[i * 4 + 2]);
        }
    }

    Bitmap Downscale(const Bitmap& bitmap, int maxEdge)
    {
        if (bitmap.Empty() || maxEdge <= 0 || (bitmap.width <= maxEdge && bitmap.height <= maxEdge))
            return bitmap;
        const double factor = static_cast<double>(maxEdge) / std::max(bitmap.width, bitmap.height);
        Bitmap out;
        out.width  = std::max(1, static_cast<int>(std::lround(bitmap.width * factor)));
        out.height = std::max(1, static_cast<int>(std::lround(bitmap.height * factor)));
        out.pixels.resize(static_cast<std::size_t>(out.width) * out.height);
        for (int y = 0; y < out.height; ++y)
        {
            const int y0 = y * bitmap.height / out.height;
            const int y1 = std::max(y0 + 1, (y + 1) * bitmap.height / out.height);
            for (int x = 0; x < out.width; ++x)
            {
                const int x0 = x * bitmap.width / out.width;
                const int x1 = std::max(x0 + 1, (x + 1) * bitmap.width / out.width);
                double r = 0, g = 0, b = 0, a = 0;
                for (int sy = y0; sy < y1; ++sy)
                {
                    for (int sx = x0; sx < x1; ++sx)
                    {
                        const std::uint32_t p = bitmap.pixels[static_cast<std::size_t>(sy) * bitmap.width + sx];
                        const double alpha    = Channel(p, 24);
                        r += Channel(p, 16) * alpha;
                        g += Channel(p, 8) * alpha;
                        b += Channel(p, 0) * alpha;
                        a += alpha;
                    }
                }
                const double n = static_cast<double>((y1 - y0) * (x1 - x0));
                const auto c   = [&](double v)
                { return static_cast<std::uint32_t>(a > 0 ? std::clamp(v / a, 0.0, 255.0) + 0.5 : 0); };
                const auto alpha = static_cast<std::uint32_t>(std::clamp(a / n, 0.0, 255.0) + 0.5);
                out.pixels[static_cast<std::size_t>(y) * out.width + x] =
                    (alpha << 24) | (c(r) << 16) | (c(g) << 8) | c(b);
            }
        }
        return out;
    }

    void TintBitmap(Bitmap& bitmap, Color color) noexcept
    {
        const std::uint32_t rgb = (static_cast<std::uint32_t>(color.r) << 16) | (color.g << 8) | color.b;
        for (auto& p : bitmap.pixels)
        {
            const std::uint32_t alpha = (p >> 24) * color.a / 255;
            p                         = (alpha << 24) | rgb;
        }
    }

    double AutoScrimOpacity(Color background, Color text, Color scrim) noexcept
    {
        background.a          = 255;
        scrim.a               = 255;
        const auto contrastAt = [&](double opacity)
        {
            const Color layer = WithAlpha(scrim, static_cast<std::uint8_t>(std::lround(opacity * 255)));
            return ContrastRatio(text, Composite(layer, background));
        };
        if (contrastAt(0) >= kContrastAANormalText)
            return 0;
        if (contrastAt(1) < kContrastAANormalText)
            return 1;
        double low = 0, high = 1;
        for (int i = 0; i < 12; ++i)
        {
            const double mid                                        = (low + high) / 2;
            (contrastAt(mid) >= kContrastAANormalText ? high : low) = mid;
        }
        return std::ceil(high * 100) / 100;
    }

    // ---- Resolving ----------------------------------------------------------------------------

    std::shared_ptr<const ResolvedBackground> ResolveBackground(const BackgroundSpec& spec, const ResolvedTheme& theme,
                                                                IMediaProbe* probe,
                                                                std::vector<Settings::ValidationIssue>& issues,
                                                                const std::string& path)
    {
        if (spec.kind == BackgroundKind::None || theme.highContrast)
            return nullptr; // high contrast: the system colours, nothing behind them
        auto out        = std::make_shared<ResolvedBackground>();
        out->kind       = spec.kind;
        out->spec       = spec;
        const auto warn = [&](const std::string& where, std::string message)
        { issues.push_back({Severity::Warning, path + where, std::move(message)}); };
        const auto color = [&](const std::string& spec_, const std::string& where, Color fallback)
        {
            std::string error;
            if (const auto c = ResolveColorSpec(spec_, theme, &error))
                return *c;
            warn(where, error);
            return fallback;
        };
        out->tint   = color(spec.tint, "/tint", Color{0, 0, 0, 0});
        out->tint.a = static_cast<std::uint8_t>(std::lround(out->tint.a * std::clamp(spec.tintOpacity, 0.0, 1.0)));

        // What the text will sit on, for "auto" and the contrast readout.
        Color average{128, 128, 128, 255};
        if (spec.kind == BackgroundKind::Gradient)
        {
            if (spec.stops.size() < 2)
                return nullptr; // reported by the loader
            const std::size_t n = spec.stops.size();
            for (std::size_t i = 0; i < n; ++i)
            {
                ResolvedBackground::Stop stop;
                stop.color  = color(spec.stops[i].color, "/stops/" + std::to_string(i), Color{128, 128, 128, 255});
                stop.offset = spec.stops[i].offset >= 0 ? spec.stops[i].offset
                                                        : static_cast<double>(i) / static_cast<double>(n - 1);
                out->stops.push_back(stop);
            }
            std::stable_sort(out->stops.begin(), out->stops.end(),
                             [](const auto& a, const auto& b) { return a.offset < b.offset; });
            double r = 0, g = 0, b = 0;
            for (const auto& stop : out->stops)
            {
                const Color c = Composite(stop.color, WithAlpha(theme.backdropTint, 255));
                r += c.r;
                g += c.g;
                b += c.b;
            }
            average = Color{static_cast<std::uint8_t>(r / n), static_cast<std::uint8_t>(g / n),
                            static_cast<std::uint8_t>(b / n), 255};
        }
        else
        {
            if (!probe)
                return nullptr;
            if (spec.source.empty())
            {
                warn("/source", std::format("A {} background needs a \"source\" file", BackgroundKindName(spec.kind)));
                return nullptr;
            }
            out->file              = Common::ToUtf16(spec.source);
            const std::string name = Common::ToUtf8(out->file.filename().wstring());
            const auto info        = probe->Probe(out->file);
            if (!info)
            {
                warn("/source", std::format("The background \"{}\" couldn't be read, so it isn't shown", name));
                return nullptr;
            }
            if (const auto problem = CheckMedia(*info, spec.kind))
            {
                warn("/source", std::format("The background \"{}\" {}, so it isn't shown", name, *problem));
                return nullptr;
            }
            out->media    = *info;
            out->animated = spec.kind != BackgroundKind::Video && info->frames > 1;
            if (out->animated && spec.kind == BackgroundKind::Image)
                out->animated = false; // "image" shows the first frame of an animation
            if (spec.kind == BackgroundKind::AnimatedImage && info->frames <= 1)
                out->kind = BackgroundKind::Image;
            if (spec.kind == BackgroundKind::Video)
            {
                if (spec.blur > 0)
                    warn("/blur", "Blur applies to pictures and gradients, not videos");
                if (spec.fit == BackgroundFit::Tile)
                    warn("/fit", "Videos can't be tiled; it fills the switcher instead");
                std::optional<Bitmap> still;
                if (!spec.poster.empty())
                {
                    out->poster           = Common::ToUtf16(spec.poster);
                    const auto posterInfo = probe->Probe(out->poster);
                    if (posterInfo && !CheckMedia(*posterInfo, BackgroundKind::Image))
                        still = probe->Still(out->poster, 1920);
                    else
                        warn("/poster", "The poster couldn't be read; the video's first frame is used instead");
                }
                if (!still)
                    still = probe->Still(out->file, 1920);
                if (still && !still->Empty())
                {
                    average    = AverageColor(Downscale(*still, 64));
                    out->still = std::make_shared<const Bitmap>(std::move(*still));
                }
            }
            else
            {
                if (out->animated && spec.blur > 0)
                    warn("/blur", "Blur applies to still pictures; the animation is shown sharp");
                // Blurred stills are decoded here once; sharp ones are left to the UI's decoder.
                const bool blur = spec.blur >= 0.5 && !out->animated;
                if (auto still = probe->Still(out->file, blur ? 1280 : 64))
                {
                    average = AverageColor(Downscale(*still, 64));
                    if (blur)
                    {
                        // Keep the blur radius in the picture's own pixels after downscaling.
                        const double shrink = static_cast<double>(std::max(still->width, still->height)) /
                                              std::max(1, std::max(info->width, info->height));
                        BlurBitmap(*still, spec.blur * shrink);
                        out->still = std::make_shared<const Bitmap>(std::move(*still));
                    }
                }
            }
        }

        // The background as seen: over the backdrop tint, at its opacity, under its tint.
        const Color base = WithAlpha(theme.backdropTint, 255);
        Color seen       = Composite(
            WithAlpha(average, static_cast<std::uint8_t>(std::lround(average.a * std::clamp(spec.opacity, 0.0, 1.0)))),
            base);
        seen             = Composite(out->tint, seen);
        const Color text = theme.Get(ColorTokens::TextPrimary);
        if (spec.scrim == "auto")
        {
            // Darken under light text, lighten under dark text.
            const Color scrim    = RelativeLuminance(text) > 0.5 ? kBlack : kWhite;
            const double opacity = AutoScrimOpacity(seen, text, scrim);
            out->scrim           = WithAlpha(scrim, static_cast<std::uint8_t>(std::lround(opacity * 255)));
        }
        else if (spec.scrim != "none" && !spec.scrim.empty())
        {
            out->scrim = color(spec.scrim, "/scrim", Color{0, 0, 0, 0});
            out->scrim.a =
                static_cast<std::uint8_t>(std::lround(out->scrim.a * std::clamp(spec.scrimOpacity, 0.0, 1.0)));
        }
        seen              = Composite(out->scrim, seen);
        out->textContrast = ContrastRatio(text, seen);
        if (out->textContrast < kContrastAANormalText)
        {
            warn("/scrim", std::format("textPrimary on this background has a contrast of {:.1f}:1; WCAG AA needs 4.5:1 "
                                       "(try \"scrim\": \"auto\")",
                                       out->textContrast));
        }
        return out;
    }

    // ---- Placement ----------------------------------------------------------------------------

    std::vector<BackgroundTile> PlaceBackground(const BackgroundSpec& spec, double mediaWidth, double mediaHeight,
                                                const Rect& area)
    {
        std::vector<BackgroundTile> tiles;
        if (mediaWidth <= 0 || mediaHeight <= 0 || area.width <= 0 || area.height <= 0)
            return tiles;
        const FractionRect& crop = spec.crop;
        const double cw          = mediaWidth * crop.width; // the part that's shown, in media pixels
        const double ch          = mediaHeight * crop.height;
        double sx = spec.scale, sy = spec.scale; // DIPs per media pixel
        switch (spec.fit)
        {
        case BackgroundFit::Fill: sx = sy = std::max(area.width / cw, area.height / ch) * spec.scale; break;
        case BackgroundFit::Fit:  sx = sy = std::min(area.width / cw, area.height / ch) * spec.scale; break;
        case BackgroundFit::Stretch:
            sx = area.width / cw * spec.scale;
            sy = area.height / ch * spec.scale;
            break;
        default: break; // tile, center: one DIP per pixel, times scale
        }
        const double dw   = cw * sx; // the shown part, in DIPs
        const double dh   = ch * sy;
        const double x    = area.x + (area.width - dw) * spec.alignX;
        const double y    = area.y + (area.height - dh) * spec.alignY;
        const auto tileAt = [&](double tx, double ty)
        {
            BackgroundTile tile;
            tile.image =
                Rect{tx - crop.x * mediaWidth * sx, ty - crop.y * mediaHeight * sy, mediaWidth * sx, mediaHeight * sy};
            // The shown part, inside the area.
            const double left   = std::max(tx, area.x);
            const double top    = std::max(ty, area.y);
            const double right  = std::min(tx + dw, area.Right());
            const double bottom = std::min(ty + dh, area.Bottom());
            tile.clip           = Rect{left, top, std::max(0.0, right - left), std::max(0.0, bottom - top)};
            return tile;
        };
        if (spec.fit != BackgroundFit::Tile)
        {
            tiles.push_back(tileAt(x, y));
            return tiles;
        }
        if (dw < 1 || dh < 1)
            return tiles;
        // Repeat from the aligned tile outwards until the area is covered.
        const double startX = x - std::ceil((x - area.x) / dw) * dw;
        const double startY = y - std::ceil((y - area.y) / dh) * dh;
        for (double ty = startY; ty < area.Bottom() - 0.01; ty += dh)
        {
            for (double tx = startX; tx < area.Right() - 0.01; tx += dw)
            {
                if (tiles.size() >= kMaxBackgroundTiles)
                    return tiles;
                tiles.push_back(tileAt(tx, ty));
            }
        }
        return tiles;
    }

    GradientPoints LinearGradientPoints(double angleDegrees) noexcept
    {
        const double a  = angleDegrees * std::numbers::pi / 180.0;
        const double dx = std::sin(a) / 2; // CSS: 0deg points up, 90deg points right
        const double dy = -std::cos(a) / 2;
        return GradientPoints{0.5 - dx, 0.5 - dy, 0.5 + dx, 0.5 + dy};
    }

    bool BackgroundMayAnimate(bool reducedMotion, bool batterySaver, bool remoteSession) noexcept
    {
        return !reducedMotion && !batterySaver && !remoteSession;
    }

    // ---- Files --------------------------------------------------------------------------------

    std::optional<std::filesystem::path> ResolveAssetPath(std::string_view reference, const AssetBase& base,
                                                          std::string* error)
    {
        const auto fail = [&](std::string message) -> std::optional<std::filesystem::path>
        {
            if (error)
                *error = std::move(message);
            return std::nullopt;
        };
        if (reference.empty())
            return fail("is empty");
        if (reference.find("://") != std::string_view::npos)
            return fail("is a web address; only files and package assets can be used");
        if (reference.starts_with("asset:"))
        {
            if (base.packageFolder.empty())
                return fail("is a package asset, but this file isn't from a package");
            const std::string_view relative    = reference.substr(6);
            const std::filesystem::path assets = base.packageFolder / L"assets";
            std::filesystem::path p = assets / std::filesystem::path(Common::ToUtf16(relative)).relative_path();
            p                       = p.lexically_normal();
            const auto rel          = p.lexically_relative(assets);
            if (relative.empty() || rel.empty() || *rel.begin() == L"..")
                return fail("points outside the package's assets");
            return p;
        }
        std::filesystem::path p(Common::ToUtf16(reference));
        if (p.is_absolute())
            return p.lexically_normal();
        if (base.fileFolder.empty())
            return fail("is relative, but built-in files can't refer to files");
        return (base.fileFolder / p).lexically_normal();
    }

    namespace
    {
        void TemplateReferences(const Json& element, const std::string& path, std::vector<std::string>& out, int depth)
        {
            if (depth > 8 || !element.is_object())
                return;
            if (element.value("type", std::string()) == "image" && element.contains("source") &&
                element["source"].is_string())
                out.push_back(path + "/source");
            if (const auto children = element.find("children"); children != element.end() && children->is_array())
            {
                for (std::size_t i = 0; i < children->size(); ++i)
                    TemplateReferences((*children)[i], path + "/children/" + std::to_string(i), out, depth + 1);
            }
        }
    }

    std::vector<std::string> FileReferences(const Json& document)
    {
        std::vector<std::string> out;
        if (!document.is_object())
            return out;
        if (const auto b = document.find("background"); b != document.end() && b->is_object())
        {
            for (const auto field : kBackgroundFileFields)
            {
                if (const auto f = b->find(field); f != b->end() && f->is_string())
                    out.push_back("/background/" + std::string(field));
            }
        }
        if (const auto b = document.find("backdrop"); b != document.end() && b->is_object())
        {
            if (const auto f = b->find("image"); f != b->end() && f->is_string() && !f->get<std::string>().empty())
                out.push_back("/backdrop/image");
        }
        for (const char* part : {"card", "panel"})
        {
            if (const auto p = document.find(part); p != document.end() && p->is_object())
            {
                if (const auto t = p->find("template"); t != p->end() && t->is_object())
                {
                    // The tree is under "root"; a bare element is accepted too.
                    const std::string path = "/" + std::string(part) + "/template";
                    if (const auto root = t->find("root"); root != t->end())
                        TemplateReferences(*root, path + "/root", out, 0);
                    else
                        TemplateReferences(*t, path, out, 0);
                }
            }
        }
        // A component file is one element.
        if (document.contains("type"))
            TemplateReferences(document, "", out, 0);
        return out;
    }

    void AbsolutizeFileReferences(Json& document, const AssetBase& base, std::vector<Settings::ValidationIssue>& issues,
                                  std::string_view fileLabel)
    {
        for (const auto& pointer : FileReferences(document))
        {
            Json& value                 = document[Json::json_pointer(pointer)];
            const std::string reference = value.get<std::string>();
            if (reference.empty())
                continue;
            std::string error;
            if (const auto resolved = ResolveAssetPath(reference, base, &error))
            {
                value = Common::ToUtf8(resolved->wstring());
            }
            else
            {
                issues.push_back({Severity::Warning, pointer,
                                  std::format("{}: \"{}\" {}, so it isn't shown", fileLabel, reference, error)});
                value = std::string();
            }
        }
    }
}
