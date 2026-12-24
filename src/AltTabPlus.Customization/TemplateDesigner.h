#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "CardTemplate.h"
#include "Catalog.h"

namespace AltTabPlus::Customization
{
    // The model behind the layout designer: one card or
    // panel template being edited. Every edit goes through the template's JSON and the loader, so
    // the designer can never make a template the switcher would refuse (caps, ids, types); each
    // accepted edit is kept as a pair of JSON patches for unlimited undo and redo. Elements are
    // addressed by their path of child indices from the root (the root is the empty path). Pure;
    // one thread.
    class TemplateDesigner
    {
    public:
        using Path = std::vector<std::size_t>;

        // `preset` is what "reset" goes back to (the built-in's template, or the template as the
        // designer opened it).
        explicit TemplateDesigner(CardTemplate start, std::optional<CardTemplate> preset = std::nullopt);

        const CardTemplate& Template() const noexcept { return m_template; }
        Settings::Json Document() const { return m_json; } // the template as written in the file
        TemplateKind Kind() const noexcept { return m_template.kind; }

        // ---- The element tree -------------------------------------------------------------
        const TemplateElement* At(const Path& path) const;
        std::optional<Path> Find(std::string_view id) const;
        std::vector<Path> AllPaths() const; // the tree in order, parents first (the tree view)
        int ElementCount() const;
        static std::string Pointer(const Path& path); // "/root/children/1/children/0"

        // ---- Edits (each undoable; a refused edit returns the reason and changes nothing) ----
        // Inserts under `parent` (a stack, shape or preview) at `index` (clamped). The id is made unique.
        std::optional<std::string> Insert(const Path& parent, std::size_t index, TemplateElement element);
        std::optional<std::string> Remove(const Path& path);
        std::optional<std::string> Duplicate(const Path& path);
        // Moves an element to another place in the tree (reorder or re-nest). `index` counts the
        // new parent's children as they are before the move.
        std::optional<std::string> MoveTo(const Path& path, const Path& newParent, std::size_t index);
        // Where MoveTo(path, newParent, index) will leave the element (to keep it selected).
        Path MovedPath(const Path& path, const Path& newParent, std::size_t index) const;

        // Dropping something on an element (dragging from the palette or the tree): before it,
        // after it, or into it as its last child.
        enum class DropAt
        {
            Before,
            After,
            Into,
        };
        // Which of those a drop at `fraction` (0 top ... 1 bottom) of an element's row means: a
        // container takes the middle half as "into"; the root only takes "into".
        static DropAt DropZone(ElementType target, bool isRoot, double fraction);
        // The parent and index (as Insert and MoveTo take them) for a drop; nullopt when nothing
        // can go there (into an element that holds none, or beside the root).
        std::optional<std::pair<Path, std::size_t>> DropPlace(const Path& target, DropAt where) const;
        // The whole template replaced (Import); it must be the same kind. One undo step.
        std::optional<std::string> Replace(const CardTemplate& replacement);
        // One property as it's written in the file: "text", "width", "style", "margin", …
        // Null removes it (back to the default).
        std::optional<std::string> Set(const Path& path, std::string_view key, const Settings::Json& value);
        // The whole element (its JSON as written in the file, children included) replaced: the
        // designer's "Edit as JSON". It must still be an element the loader accepts.
        std::optional<std::string> SetElement(const Path& path, const Settings::Json& element);
        // The format Narrator reads for each card ("{title}, {appName}"); card templates only.
        std::optional<std::string> SetAccessibleName(const std::string& format);
        // Moves the element by changing its margins: in a layered parent by its anchor (so it
        // really moves dx, dy), in a stack by its leading margins. Margins don't go below 0.
        std::optional<std::string> Nudge(const Path& path, double dx, double dy);
        // A fixed size in DIPs (from the resize handles).
        std::optional<std::string> Resize(const Path& path, double width, double height);
        // Lines the element up with its parent's edge or centre. In a layered parent this sets the
        // anchor on that axis and clears the margins on it; in a stack it sets the alignment across
        // the stack (along the stack the order decides, so that axis is refused).
        enum class AlignTo
        {
            Left,
            CenterX,
            Right,
            Top,
            CenterY,
            Bottom,
        };
        std::optional<std::string> Align(const Path& path, AlignTo edge);
        // Spreads the children of `parent` evenly along one axis. In a layered parent the first and
        // last stay put and the ones between get equal gaps (needs three or more visible children;
        // `placed` is SolveTemplate's result for Template()). In a stack, along its direction, it
        // clears the children's margins on that axis so the stack's spacing alone decides. One undo step.
        std::optional<std::string> Distribute(const Path& parent, bool horizontal,
                                              const std::vector<PlacedElement>& placed);
        // Back to the preset's element with the same id (and children), or the whole preset.
        std::optional<std::string> Reset(const Path& path);
        std::optional<std::string> ResetAll();

        bool CanUndo() const noexcept { return m_done > 0; }
        bool CanRedo() const noexcept { return m_done < m_history.size(); }
        bool Undo();
        bool Redo();
        bool Modified() const { return m_json != m_saved; }
        void MarkSaved() { m_saved = m_json; }

        // ---- Quick parts (the designer's Quick tab) -----------------------------------------
        // The parts of a card a person thinks of: the icon, the title, the close button, the
        // preview, a separator. Every element that isn't the root or a container (a stack, or a
        // shape with children), in tree order; the preview counts even with badges on it. Panel templates have none:
        // their elements are always shown.
        struct Part
        {
            Path path;
            const TemplateElement* element = nullptr; // valid until the next edit
            bool shown                     = true;
        };
        std::vector<Part> Parts() const;
        // Hides a part (its "visible" becomes the never-true condition {"any": []}) or shows it
        // again (the preset's condition for the same id, or none). One undo step; nothing when it
        // already is that way.
        std::optional<std::string> SetShown(const Path& path, bool shown);
        // {"any": []}: what SetShown(false) writes.
        static bool IsNever(const ElementCondition& condition);

        // ---- Palette ------------------------------------------------------------------------
        // A new element of a type with sensible defaults, and a text element bound to a field
        // (what dragging a field from the palette creates).
        static TemplateElement NewElement(ElementType type);
        static TemplateElement FieldElement(std::string_view field);
        // The element types the palette offers for this kind of template.
        std::vector<ElementType> PaletteTypes() const;

    private:
        std::optional<std::string> Apply(Settings::Json next);
        std::string UniqueId(std::string base) const;

        CardTemplate m_template;
        CardTemplate m_preset;
        Settings::Json m_json;
        Settings::Json m_saved;
        struct Step
        {
            Settings::Json forward; // RFC 6902 patches
            Settings::Json backward;
        };
        std::vector<Step> m_history;
        std::size_t m_done = 0; // steps applied (the rest are redo)
    };

    // What a file chosen for the designer's Import gives: a whole template from a layout file
    // (its own `card.template`/`panel.template`, or the v1 equivalent; "basedOn" is followed
    // through `catalog`), or one element from a component file (an element object with a "type").
    // `error` says why neither could be read.
    struct ImportedTemplate
    {
        std::optional<CardTemplate> whole;
        std::optional<TemplateElement> element;
        std::string error;
    };
    ImportedTemplate ReadTemplateFile(const Catalog& catalog, const Settings::Json& file, TemplateKind kind,
                                      const Typography& typography = {});

    // ---- Snapping (pure) -------------------------------------------------------------------

    struct SnapGuide
    {
        bool vertical = true; // a vertical line at `at` (x), else horizontal (y)
        double at     = 0;
    };
    struct SnapResult
    {
        double dx = 0, dy = 0; // the move after snapping
        std::vector<SnapGuide> guides;
    };
    // Snaps `moving` moved by (dx, dy) to the edges and centres of `targets` (its parent and its
    // siblings) within `threshold` DIPs, per axis.
    SnapResult SnapMove(const Rect& moving, double dx, double dy, const std::vector<Rect>& targets,
                        double threshold = 4);

    // ---- Cost readout -----------------------------------------

    struct TemplateCost
    {
        int elementsPerCard = 0;
        int cards           = 0;
        double estimatedMs  = 0; // first frame, p95
        bool overBudget     = false;
        bool overCaps       = false;
    };
    // Estimated from docs/benchmark.md (32 windows: Compact ≈ 2 elements a card ≈ 10 ms, Grid ≈ 6
    // ≈ 20 ms): a fixed part plus a cost per element drawn. `budgetMs` is the layout's
    // budget (33 ms; 16 for Search List).
    inline constexpr double kFrameBaseMs       = 8.0;
    inline constexpr double kFramePerElementMs = 0.06;
    TemplateCost EstimateCost(const CardTemplate& card, int cards, double budgetMs = 33);
}
