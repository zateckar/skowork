#include "ui/generated_chart_view.h"

#include <algorithm>
#include <cmath>

#include "ui/text16.h"

namespace wb::ui {
namespace {

// A value as written in the surface ("24", "8.5"), without a trailing ".0".
std::u16string value_text(const json& value) {
    if (value.is_number_integer() || value.is_number_unsigned()) return to_utf16(value.dump());
    const double v = value.get<double>();
    if (std::abs(v - std::round(v)) < 1e-9 && std::abs(v) < 1e15) return to_utf16(std::to_string(static_cast<long long>(std::llround(v))));
    return to_utf16(value.dump());
}

// The plot with its own labels (improve-chat-content D6): each value above its bar or next to its point, each category
// under it. Values and categories are also in the plot's accessible name, so nothing is repeated as visible text.
class GeneratedChartPlot : public Node {
public:
    GeneratedChartPlot(Ui& ui, std::string id, std::u16string described, GeneratedChartData data, std::vector<std::u16string> values, bool bar)
        : Node(std::move(id)), ui_(ui), data_(std::move(data)), values_(std::move(values)), bar_(bar) {
        role = Role::image;
        name = std::move(described);
        height = Sizing::fixed;
        fixed_h = 200;
    }

    void draw(Canvas& canvas) override {
        const Rect f = frame().inset(6);
        if (f.empty()) return;
        constexpr float kTop = 22, kBottom = 22;
        const Rect plot{f.x, f.y + kTop, f.w, std::max(1.f, f.h - kTop - kBottom)};
        canvas.push_clip(f);
        const float baseline = plot.y + plot.h * static_cast<float>(1 - data_.zero);
        canvas.line(plot.x, baseline, plot.right(), baseline, Paint::border);
        const size_t count = data_.points.size();
        const float step = count ? plot.w / static_cast<float>(count) : plot.w;
        float previous_x = 0, previous_y = 0;
        for (size_t i = 0; i < count; ++i) {
            const float x = plot.x + (static_cast<float>(i) + 0.5f) * step;
            const float y = plot.y + plot.h * static_cast<float>(1 - data_.points[i].position);
            if (bar_) {
                const float bar_width = std::max(1.f, std::min(step * 0.6f, 96.f));
                canvas.fill({x - bar_width / 2, std::min(y, baseline), bar_width, std::abs(y - baseline)}, Paint::accent);
            } else {
                if (i) canvas.line(previous_x, previous_y, x, y, Paint::accent, 2);
                canvas.round({x - 3, y - 3, 6, 6}, 3, Paint::accent);
                previous_x = x;
                previous_y = y;
            }
            centred(canvas, values_[i], x, std::min(y, baseline) - kTop - (bar_ ? -2.f : 4.f), step, Paint::text);
            centred(canvas, ui::to_utf16(data_.points[i].label), x, plot.bottom() + 4, step, Paint::text_secondary);
        }
        canvas.pop_clip();
    }

private:
    // Text centred on x within one category's width, cut at that width.
    void centred(Canvas& canvas, const std::u16string& text, float x, float y, float room, Paint color) {
        const float w = std::max(1.f, room - 4);
        const Size s = ui_.measure_text(text, TextStyle::caption, 100000.f, false);
        const float tw = std::min(s.w, w);
        canvas.push_clip({x - w / 2, y, w, s.h + 2});
        canvas.text(ui_.layout(text, TextStyle::caption, 100000.f, false), x - tw / 2, y, color);
        canvas.pop_clip();
    }

    Ui& ui_;
    GeneratedChartData data_;
    std::vector<std::u16string> values_;
    bool bar_;
};
}  // namespace

GeneratedChartView::GeneratedChartView(Ui& ui, const json& component, GeneratedCitationResolver resolver)
    : Box(jstr(component, "id"), Paint::surface, 6, Paint::border) {
    role = Role::group;
    name = to_utf16(jstr(component, "label"));
    padding = Insets::all(8);
    gap = 6;
    emplace<Label>(ui, name, TextStyle::body_strong);
    if (component.contains("citations")) add_generated_citations(ui, *this, component["citations"], resolver, automation_id());
    auto data = generated_chart_data(component);
    if (!data) return;  // The host only constructs a view after validating the whole surface.
    const auto& points = component["points"];
    const std::u16string unit = to_utf16(data->unit);
    std::vector<std::u16string> values;
    std::u16string described = name;
    for (size_t i = 0; i < data->points.size(); ++i) {
        values.push_back(value_text(points[i]["value"]));
        described += (i ? u", " : u": ") + to_utf16(data->points[i].label) + u" " + values.back() + u" " + unit;
    }
    emplace<GeneratedChartPlot>(ui, automation_id() + "-plot", described, *data, values, jstr(component, "type") == "bar");
    // Only points that cite a source keep a visible line, for their citation links.
    for (size_t i = 0; i < data->points.size(); ++i) {
        const auto& point = points[i];
        if (!point.contains("citations") || point["citations"].empty()) continue;
        auto* group = emplace<Box>();
        group->axis = Axis::row;
        group->gap = 6;
        group->emplace<Label>(ui, to_utf16(data->points[i].label) + u": " + values[i] + u" " + unit, TextStyle::caption, Paint::text_secondary, false);
        add_generated_citations(ui, *group, point["citations"], resolver, automation_id() + "-point-" + std::to_string(i));
    }
}

}  // namespace wb::ui
