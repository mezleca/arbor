#include <arbor/style/state.hpp>
#include <arbor/runtime.hpp>
#include <arbor/layout/container.hpp>
#include <arbor/layout/virtual-layout.hpp>
#include <arbor/surface.hpp>
#include <arbor/widgets/box.hpp>
#include <arbor/widgets/button.hpp>
#include <arbor/widgets/checkbox.hpp>
#include <arbor/widgets/color-picker.hpp>
#include <arbor/widgets/context-menu.hpp>
#include <arbor/widgets/dropdown.hpp>
#include <arbor/widgets/image.hpp>
#include <arbor/widgets/number-input.hpp>
#include <arbor/widgets/text.hpp>
#include <arbor/widgets/text-input.hpp>
#include "imgui-context.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <algorithm>
#include <imgui.h>
#include <string>
#include <vector>

using namespace ui;

TEST_CASE("composed text fields keep accessories separate from editing", "[TextInputWidget][composition]") {
    Runtime runtime;
    auto surface = ui_test::make_surface(runtime);
    auto& input = surface.root().add<TextInputWidget>(std::string("hello world"));
    input.set_size({px(360.0f), fit()});
    input.leading().add<TextWidget>("Search");
    auto& clear = input.trailing().add<ButtonWidget>("Clear");
    clear.on_click([&input] { input.set_value(""); });
    int filtered = 0;
    input.set_flags(ImGuiInputTextFlags_CallbackCharFilter | ImGuiInputTextFlags_CallbackResize);
    input.set_callback(
        [](ImGuiInputTextCallbackData* data) {
            ++*static_cast<int*>(data->UserData);
            return data->EventChar == 'x' ? 1 : 0;
        },
        &filtered
    );
    const auto context = ui_test::prepare_surface(surface, {500.0f, 250.0f});
    input.focus();
    ui_test::draw_surface(surface);
    ui_test::draw_surface(surface);
    input.set_selection(6, 11);
    ui_test::draw_surface(surface);
    REQUIRE(input.selection().start == 6);
    REQUIRE(input.replace_selection("team"));
    ui_test::draw_surface(surface);
    ImGui::GetIO().AddInputCharactersUTF8("x!");
    ui_test::draw_surface(surface);
    REQUIRE(input.value() == "hello team!");
    REQUIRE(filtered == 2);
    REQUIRE_FALSE(input.flags() & ImGuiInputTextFlags_CallbackResize);
    const ImVec2 position = ui_test::center(clear.layout().visual_rect());
    REQUIRE_FALSE(input.field().layout().visual_rect().contains(position));
    auto down = ui_test::pointer_event(EventType::PointerDown, position);
    auto up = ui_test::pointer_event(EventType::PointerUp, position);
    surface.dispatch(down);
    surface.dispatch(up);
    REQUIRE(input.value().empty());
    REQUIRE_FALSE(input.input_state().focused);
}

TEST_CASE("multiline inputs grow within their row limits and submit separately", "[TextInputWidget][multiline]") {
    Runtime runtime;
    auto surface = ui_test::make_surface(runtime);
    auto& input = surface.root().add<TextInputWidget>();
    input.set_multiline().set_rows(1, 3).set_submit_mode(TextSubmitMode::Enter).set_hint("Message");
    input.leading().add<ButtonWidget>("Mention");
    input.set_size({px(320.0f), fit()});
    int submissions = 0;
    input.on_submit([&] { ++submissions; });
    const auto context = ui_test::prepare_surface(surface, {500.0f, 400.0f});
    input.focus();
    ui_test::draw_surface(surface);
    ui_test::draw_surface(surface);
    const float initial_height = input.layout().size().y;
    input.set_value("one\ntwo\nthree\nfour");
    ui_test::draw_surface(surface);
    REQUIRE(input.layout().size().y > initial_height);
    const float maximum_height = input.layout().size().y;
    input.set_value("one\ntwo\nthree\nfour\nfive");
    ui_test::draw_surface(surface);
    REQUIRE(input.layout().size().y == maximum_height);
    auto& io = ImGui::GetIO();
    io.AddKeyEvent(ImGuiMod_Shift, true);
    io.AddKeyEvent(ImGuiKey_Enter, true);
    ui_test::draw_surface(surface);
    REQUIRE(input.value().ends_with('\n'));
    REQUIRE(submissions == 0);
    io.AddKeyEvent(ImGuiKey_Enter, false);
    io.AddKeyEvent(ImGuiMod_Shift, false);
    ui_test::draw_surface(surface);
    io.AddKeyEvent(ImGuiKey_Enter, true);
    ui_test::draw_surface(surface);
    REQUIRE(submissions == 1);
}

TEST_CASE("dropdown search fields survive filtering in the header and trigger", "[DropdownWidget][composition]") {
    Runtime runtime;
    auto surface = ui_test::make_surface(runtime);
    auto& dropdown = surface.root().add<DropdownWidget>();
    dropdown.set_size({px(300.0f), fit()});
    int selections = 0;
    dropdown.on_select([&] { ++selections; });
    const bool trigger = GENERATE(false, true);
    Container& host = trigger ? dropdown.trigger() : dropdown.header();
    auto& search = host.add<TextInputWidget>();
    search.on_change([&] {
        dropdown.set_options({{search.value(), "yes"}, {"Unavailable", "no", false}});
        dropdown.open();
    });
    auto& footer = dropdown.footer().add<TextWidget>("Footer");
    dropdown.set_options({{"Unavailable", "no", false}});
    dropdown.set_options({{"Available", "yes"}, {"Unavailable", "no", false}});
    const auto context = ui_test::prepare_surface(surface, {500.0f, 300.0f});
    if (!trigger) dropdown.open();
    search.focus();
    ui_test::draw_surface(surface);
    ui_test::draw_surface(surface);
    REQUIRE(search.parent() == &host);
    REQUIRE(footer.parent() == &dropdown.footer());
    auto down = ui_test::pointer_event(EventType::PointerDown, ui_test::center(search.frame().layout().visual_rect()));
    surface.dispatch(down);
    REQUIRE_FALSE(down.native_input_blocked);
    ui_test::draw_surface(surface);
    ui_test::draw_surface(surface);
    ImGui::GetIO().AddInputCharactersUTF8("a");
    ui_test::draw_surface(surface);
    ui_test::draw_surface(surface);
    REQUIRE(dropdown.is_open());
    ImGui::GetIO().AddInputCharactersUTF8("b");
    ui_test::draw_surface(surface);
    REQUIRE(search.value() == "ab");
    REQUIRE_FALSE(dropdown.select_value("no"));
    REQUIRE(dropdown.is_open());
    REQUIRE(dropdown.select_value("yes"));
    dropdown.open();
    REQUIRE_FALSE(dropdown.select_value("yes"));
    REQUIRE_FALSE(dropdown.is_open());
    REQUIRE(selections == 2);
}

TEST_CASE("number input bounds preserve 64 bit integers", "[NumberInputWidget][range]") {
    constexpr std::uint64_t minimum = (std::uint64_t{1} << 53) + 1;
    NumberInputWidget<std::uint64_t> input;
    input.set_range(minimum + 4, minimum);
    REQUIRE(input.minimum() == minimum);
    REQUIRE(input.maximum() == minimum + 4);
}

TEST_CASE("color picker synchronizes hexadecimal without quantizing programmatic colors", "[ColorPickerWidget][composition]") {
    ColorPickerWidget picker;
    const Color color = rgb(0.1234f, 0.5678f, 0.9012f);
    REQUIRE(picker.set_color(color));
    auto* hex = static_cast<TextInputWidget*>(picker.popup().find("hex"));
    REQUIRE(hex != nullptr);
    REQUIRE(hex->value().size() == 9);
    picker.set_alpha_visible(false);
    REQUIRE(hex->value().size() == 7);
    REQUIRE(picker.color() == color);
}

TEST_CASE("available text wrapping follows parent resizing", "[TextWidget][composition]") {
    Runtime runtime;
    auto surface = ui_test::make_surface(runtime);
    auto& parent = surface.root().add<Container>("parent");
    parent.set_size({px(140.0f), fit()});
    auto& text = parent.add<TextWidget>("A responsive description that wraps to the available width.");
    text.set_size({grow(), fit()});
    text.set_wrap_available();
    const auto context = ui_test::prepare_surface(surface, {600.0f, 300.0f});
    ui_test::draw_surface(surface);
    const float narrow = text.layout().size().y;
    parent.set_size({px(450.0f), fit()});
    ui_test::draw_surface(surface);
    REQUIRE(text.layout().size().y < narrow);
}

TEST_CASE("widget tooltips follow pointer hover", "[Widget][tooltip]") {
    Runtime runtime;
    ui::Surface surface = ui_test::make_surface(runtime);
    auto& box = surface.root().add<BoxWidget>("box");
    box.set_size({px(120.0F), px(80.0F)});

    int tooltip_draws = 0;
    box.set_tooltip([&tooltip_draws] { ++tooltip_draws; });

    const auto surface_context = ui_test::prepare_surface(surface, {200.0F, 150.0F});
    ui_test::draw_surface(surface);
    REQUIRE(tooltip_draws == 0);

    UiEvent move = ui_test::pointer_event(EventType::PointerMove, ui_test::center(box.layout().visual_rect()));
    surface.dispatch(move);
    ui_test::draw_surface(surface);
    REQUIRE(tooltip_draws == 1);

    move = ui_test::pointer_event(EventType::PointerMove, {190.0F, 140.0F});
    surface.dispatch(move);
    ui_test::draw_surface(surface);
    REQUIRE(tooltip_draws == 1);
}

TEST_CASE("text input separates edits and submission and reloads active values", "[TextInputWidget][input][regression]") {
    Runtime runtime;
    auto surface = ui_test::make_surface(runtime);
    std::string value;
    int changes = 0;
    int submissions = 0;
    auto& input = surface.root().add<TextInputWidget>(value);
    input.set_size({px(300.0f), px(48.0f)});
    input.set_hint("Search").on_submit([&] { ++submissions; });
    input.on_change([&] { ++changes; });
    const auto context = ui_test::prepare_surface(surface, {400.0f, 180.0f});
    ui_test::draw_surface(surface);
    auto press = ui_test::pointer_event(EventType::PointerDown, ui_test::center(input.frame().layout().visual_rect()));
    surface.dispatch(press);
    ui_test::draw_surface(surface);
    ui_test::draw_surface(surface);

    auto& io = ImGui::GetIO();
    io.AddInputCharactersUTF8("hello");
    ui_test::draw_surface(surface);
    REQUIRE(value == "hello");
    REQUIRE(changes == 1);
    REQUIRE(submissions == 0);

    REQUIRE(input.set_value("replacement"));
    REQUIRE(changes == 2);
    io.AddInputCharactersUTF8("!");
    ui_test::draw_surface(surface);
    REQUIRE(value == "replacement!");
    REQUIRE(changes == 3);
    REQUIRE_FALSE(input.set_value(value));

    io.AddKeyEvent(ImGuiKey_Enter, true);
    ui_test::draw_surface(surface);
    REQUIRE(submissions == 1);
    REQUIRE(changes == 3);
    io.AddKeyEvent(ImGuiKey_Enter, false);
    ui_test::draw_surface(surface);
    REQUIRE(submissions == 1);
}

TEST_CASE("image fit preserves the texture aspect ratio", "[ImageWidget][fit]") {
    class ProbeTexture final : public Texture {
    public:
        ImVec2 size() const override {
            return {200.0F, 100.0F};
        }

        ImTextureID get(ImVec2 size) override {
            requested_size = size;
            return {};
        }

        void release_context(ImGuiContext*) override {}

        ImVec2 requested_size;
    };

    ProbeTexture texture;
    Runtime runtime;

    Surface surface = ui_test::make_surface(runtime);
    const ImGuiContextScope scope(surface.imgui_context());
    ImGui::GetIO().DisplaySize = {800.0f, 600.0f};
    ImGui::GetIO().BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    auto& viewport = surface.root().add<Container>("scaled images");
    viewport.set_size({px(100.0f), px(100.0f)});
    auto& scaled = viewport.add<ImageWidget>(&texture);
    scaled.set_size({grow(), grow()});
    scaled.set_fit(ImageFit::Contain);
    ui_test::draw_surface(surface);
    REQUIRE(texture.requested_size.x == Catch::Approx(100.0f));
    REQUIRE(texture.requested_size.y == Catch::Approx(50.0f));

    viewport.set_size({px(200.0f), px(100.0f)});
    ui_test::draw_surface(surface);
    REQUIRE(texture.requested_size.x == Catch::Approx(200.0f));
    REQUIRE(texture.requested_size.y == Catch::Approx(100.0f));
    viewport.set_size({px(100.0f), px(100.0f)});

    for (float scale : {1.0f, 1.5f, 2.0f, 1.0f}) {
        surface.set_scale(scale);
        for (const auto& [fit, expected] : {
                 std::pair{ImageFit::Fill, ImVec2{100.0f, 100.0f}},
                 std::pair{ImageFit::Contain, ImVec2{100.0f, 50.0f}},
                 std::pair{ImageFit::Cover, ImVec2{200.0f, 100.0f}},
             }) {
            scaled.set_fit(fit);
            ui_test::draw_surface(surface);
            CHECK(texture.requested_size.x == Catch::Approx(expected.x * scale).margin(1.0f));
            CHECK(texture.requested_size.y == Catch::Approx(expected.y * scale).margin(1.0f));
        }
    }
}

TEST_CASE("color picker opens outside its parent and blocks content input", "[color-picker][container][regression]") {
    Runtime runtime;
    ui::Surface surface = ui_test::make_surface(runtime);
    Color color = rgb(0.26F, 0.59F, 0.98F);
    bool checked = false;

    auto& page = surface.root().add<Container>("page");
    page.set_size({px(360.0F), px(200.0F)});
    auto& section = page.add<Container>("section");
    auto& picker = section.add<ColorPickerWidget>(color, "color");
    auto& checkbox = surface.root().add<CheckboxWidget>(checked, "enabled");

    const auto surface_context = ui_test::prepare_surface(surface, {400.0F, 300.0F});
    ui_test::draw_surface(surface);

    const ImVec2 preview_center = ui_test::center(picker.preview().layout().visual_rect());
    UiEvent down = ui_test::pointer_event(EventType::PointerDown, preview_center);
    UiEvent up = ui_test::pointer_event(EventType::PointerUp, preview_center);
    surface.dispatch(down);
    surface.dispatch(up);

    ui_test::draw_surface(surface);
    REQUIRE(picker.is_open());
    const Rect popup_rect = picker.popup().layout().visual_rect();
    REQUIRE(popup_rect.valid());
    REQUIRE(picker.popup().layout().intrinsic_size().y > picker.popup().children().back()->layout().intrinsic_size().y);

    const ImVec2 popup_center = ui_test::center(popup_rect);
    down.position = popup_center;
    up.position = popup_center;
    surface.dispatch(down);
    surface.dispatch(up);
    REQUIRE_FALSE(down.native_input_blocked);
    REQUIRE_FALSE(up.native_input_blocked);

    surface.input_router().register_target(checkbox, popup_rect);
    surface.dispatch(down);
    surface.dispatch(up);
    REQUIRE_FALSE(checked);
}

TEST_CASE("color pickers share the native popup stack", "[color-picker][regression]") {
    Runtime runtime;
    ui::Surface surface = ui_test::make_surface(runtime);
    Color first_color = rgb(0.26F, 0.59F, 0.98F);
    Color second_color = rgb(0.98F, 0.59F, 0.26F);
    auto& first = surface.root().add<ColorPickerWidget>(first_color, "first");
    auto& second = surface.root().add<ColorPickerWidget>(second_color, "second");

    const auto surface_context = ui_test::prepare_surface(surface, {640.0F, 480.0F});
    first.open();
    ui_test::draw_surface(surface);
    REQUIRE(first.is_open());

    second.open();
    ui_test::draw_surface(surface);
    ui_test::draw_surface(surface);

    REQUIRE_FALSE(first.is_open());
    REQUIRE(second.is_open());
}

TEST_CASE("dropdown options use framework input and select their value", "[DropdownWidget][input][regression]") {
    Runtime runtime;
    ui::Surface surface = ui_test::make_surface(runtime);
    std::string value = "light";
    int changes = 0;
    auto& dropdown = surface.root().add<DropdownWidget>(
        value, std::vector<DropdownOption>{{"light", "light"}, {"dark", "dark"}}, "", LabelPlacement::Above, "theme"
    );
    dropdown.set_size({px(180.0F), px(32.0F)});
    dropdown.on_change([&changes] { ++changes; });

    const auto surface_context = ui_test::prepare_surface(surface, {400.0F, 240.0F});

    ui_test::draw_surface(surface);
    const Rect trigger_rect = dropdown.trigger().layout().visual_rect();
    const ImVec2 trigger_center = ui_test::center(trigger_rect);

    UiEvent down = ui_test::pointer_event(EventType::PointerDown, trigger_center);
    surface.dispatch(down);
    REQUIRE(down.native_input_blocked);

    UiEvent up = ui_test::pointer_event(EventType::PointerUp, trigger_center);
    surface.dispatch(up);
    REQUIRE(up.native_input_blocked);
    ui_test::draw_surface(surface);

    const Rect body_rect = dropdown.body().layout().visual_rect();
    const float item_height = body_rect.size().y * 0.5F;
    const ImVec2 option_position = {
        ui_test::center(body_rect).x,
        body_rect.min.y + (item_height * 1.5F),
    };
    const ui::Node* option = surface.input_router().node_at(option_position);
    REQUIRE(option != nullptr);
    REQUIRE(option->type_name() == "DropdownOption");

    UiEvent move = ui_test::pointer_event(EventType::PointerMove, option_position);
    surface.dispatch(move);
    REQUIRE(ImGui::GetMouseCursor() == ImGuiMouseCursor_Hand);

    down = ui_test::pointer_event(EventType::PointerDown, option_position);
    surface.dispatch(down);
    up = ui_test::pointer_event(EventType::PointerUp, option_position);
    surface.dispatch(up);
    REQUIRE(value == "dark");
    REQUIRE_FALSE(dropdown.is_open());

    ui_test::draw_surface(surface);
    REQUIRE(changes == 1);
}

TEST_CASE("text measurement follows style insets animation and line height", "[TextWidget][layout][style][animation]") {
    Runtime runtime;
    ui::Surface surface = ui_test::make_surface(runtime);
    TextWidget text("padded text");
    text.style().padding({});
    const auto surface_context = ui_test::prepare_surface(surface, {400.0F, 180.0F});
    surface.begin_frame();
    ImVec2 expected = ImGui::CalcTextSize("padded text");

    SECTION("padding and borders") {
        text.style().padding({5.0F, 3.0F}).border(BorderEdge{1.0F, BorderType::Solid});
        expected.x += 12.0F;
        expected.y += 8.0F;
    }
    SECTION("animated padding") {
        text.animate().to(StyleAnimationProperty::PaddingX, 10.0F, {0.1F, easing::linear});
        text.update(0.05F);
        expected.x += 10.0F;
    }
    SECTION("line height") {
        text.set_text("first line\nsecond line");
        text.style().line_height(1.5F);
        expected = ImGui::CalcTextSize("first line\nsecond line");
        expected.y *= 1.5F;
    }

    ImGui::Begin("text-measurement");
    text.draw();
    ImGui::End();
    surface.end_frame();

    CHECK(text.layout().size().x == Catch::Approx(expected.x));
    CHECK(text.layout().size().y == Catch::Approx(expected.y));
}

TEST_CASE("text reports overflow only when its allocated box cannot fit the content", "[TextWidget][layout]") {
    Runtime runtime;
    Surface surface = ui_test::make_surface(runtime);
    auto& text = surface.root().add<TextWidget>("one two three four five six");
    text.set_wrap_available();
    bool overflows = false;

    SECTION("wrapped text fits a tall box") {
        text.set_size({px(50.0f), fit()});
    }
    SECTION("wrapped text exceeds a short box") {
        text.set_size({px(50.0f), px(20.0f)});
        overflows = true;
    }
    SECTION("short text fits the preview box") {
        text.set_text("one").set_size({px(50.0f), px(20.0f)});
    }

    const auto context = ui_test::prepare_surface(surface, {320.0f, 240.0f});
    ui_test::draw_surface(surface);
    CHECK(text.text_overflows() == overflows);
}

TEST_CASE("dropdown keyboard navigation belongs to its focused branch", "[DropdownWidget][input][focus]") {
    Runtime runtime;
    Surface surface = ui_test::make_surface(runtime);
    auto& input = surface.root().add<TextInputWidget>();
    auto& dropdown =
        surface.root().add<DropdownWidget>(std::string{"one"}, std::vector<DropdownOption>{{"one", "one"}, {"two", "two"}});
    const auto context = ui_test::prepare_surface(surface, {320.0f, 240.0f});
    ui_test::draw_surface(surface);

    for (Node* focused : {static_cast<Node*>(nullptr), static_cast<Node*>(&input)}) {
        REQUIRE(surface.input_router().set_focus(focused));
        for (ImGuiKey key : {ImGuiKey_Enter, ImGuiKey_DownArrow}) {
            UiEvent event = UiEvent::make(EventType::KeyDown);
            event.key = key;
            surface.dispatch(event);
            CHECK_FALSE(dropdown.is_open());
        }
    }

    REQUIRE(surface.input_router().set_focus(&dropdown.trigger()));
    UiEvent enter = UiEvent::make(EventType::KeyDown);
    enter.key = ImGuiKey_Enter;
    surface.dispatch(enter);
    CHECK(dropdown.is_open());
}

TEST_CASE("value widgets notify only when their value changes", "[Widget][change]") {
    bool checked = false;
    int number = 1;
    std::string choice = "one";
    std::string text = "before";
    int changes = 0;

    CheckboxWidget checkbox(checked, "checked");
    NumberInputWidget<int> input(number);
    DropdownWidget dropdown(choice, {{"one", "one"}, {"two", "two"}});
    TextInputWidget text_input(text);

    checkbox.on_change([&changes] { ++changes; });
    input.on_change([&changes] { ++changes; });
    dropdown.on_change([&changes] { ++changes; });
    text_input.on_change([&changes] { ++changes; });

    REQUIRE(checkbox.set_checked(true));
    REQUIRE(changes == 1);
    REQUIRE(input.set_value(2));
    REQUIRE(changes == 2);
    REQUIRE(dropdown.select_value("two"));
    REQUIRE(changes == 3);
    REQUIRE(text_input.set_value("after"));
    REQUIRE(changes == 4);

    REQUIRE_FALSE(checkbox.set_checked(true));
    REQUIRE_FALSE(input.set_value(2));
    REQUIRE_FALSE(dropdown.select_value("two"));
    REQUIRE_FALSE(text_input.set_value("after"));
    REQUIRE(changes == 4);
}

TEST_CASE("paint-only styles and animations do not invalidate measurement", "[VisualState][animation][regression]") {
    VisualState state;
    int invalidations = 0;

    state.set_change_callback(&invalidations, [](void* owner, bool) { ++*static_cast<int*>(owner); });
    state.animate().to(StyleAnimationProperty::Color, rgb(1.0F, 0.0F, 0.0F), {0.2F, easing::linear});
    state.update(0.1F);
    REQUIRE(invalidations == 0);

    state.cancel_animations();
    state.animate().to(StyleAnimationProperty::PaddingX, 10.0F, {0.2F, easing::linear});
    state.update(0.1F);
    REQUIRE(invalidations == 1);
    REQUIRE(state.computed_style().padding().left == Catch::Approx(5.0F));
}

TEST_CASE("released animation properties return to the configured style", "[VisualState][animation]") {
    VisualState state;
    const Color default_color = rgb(0.0F, 0.0F, 0.0F);
    const Color hover_color = rgb(0.0F, 1.0F, 0.0F);
    const Color flash_color = rgb(1.0F, 0.0F, 0.0F);
    state.style().background_color(default_color);
    state.animate()
        .to(StyleAnimationProperty::BackgroundColor, flash_color)
        .then(0.05F)
        .release(StyleAnimationProperty::BackgroundColor, {0.1F, easing::linear});

    state.update(0.0F);
    REQUIRE(state.computed_style().background_color().value.rgba().x == Catch::Approx(1.0F));

    state.style().background_color(hover_color);
    state.update(0.1F);

    REQUIRE(state.computed_style().background_color().value.rgba().x == Catch::Approx(0.5F));
    REQUIRE(state.computed_style().background_color().value.rgba().y == Catch::Approx(0.5F));

    state.update(0.05F);

    REQUIRE(state.computed_style().background_color().value.rgba().x == Catch::Approx(0.0F));
    REQUIRE(state.computed_style().background_color().value.rgba().y == Catch::Approx(1.0F));
    REQUIRE_FALSE(state.transitioning());
}

TEST_CASE("interrupted animations release from their displayed value", "[VisualState][animation]") {
    VisualState state;
    state.style().padding({2.0F, 0.0F});
    state.animate().to(StyleAnimationProperty::PaddingX, 20.0F, {0.2F, easing::linear});
    state.update(0.1F);

    state.animate().release(StyleAnimationProperty::PaddingX, {0.1F, easing::linear});
    state.update(0.05F);

    REQUIRE(state.computed_style().padding().left == Catch::Approx(6.5F));

    state.update(0.05F);

    REQUIRE(state.computed_style().padding().left == Catch::Approx(2.0F));
    REQUIRE_FALSE(state.transitioning());
}

TEST_CASE("animation sequences transform style presentation values", "[VisualState][animation][transform]") {
    VisualState state;
    state.animate()
        .to(StyleAnimationProperty::Rotation, 40.0F, {0.2F, easing::linear})
        .to(StyleAnimationProperty::Scale, ImVec2{1.4F, 0.8F}, {0.2F, easing::linear});
    state.update(0.1F);

    REQUIRE(state.computed_style().rotation() == Catch::Approx(20.0F));
    REQUIRE(state.computed_style().scale().x == Catch::Approx(1.2F));
    REQUIRE(state.computed_style().scale().y == Catch::Approx(0.9F));

    state.animate().by(StyleAnimationProperty::Rotation, 30.0F, {0.1F, easing::linear});
    state.update(0.1F);

    REQUIRE(state.computed_style().rotation() == Catch::Approx(50.0F));

    state.animate().release_all({0.1F, easing::linear});
    state.update(0.1F);

    REQUIRE(state.computed_style().rotation() == Catch::Approx(0.0F));
    REQUIRE(state.computed_style().scale().x == Catch::Approx(1.0F));
    REQUIRE(state.computed_style().scale().y == Catch::Approx(1.0F));
}

TEST_CASE("animation sequence steps continue from the preceding track", "[VisualState][animation]") {
    VisualState state;
    state.animate()
        .to(StyleAnimationProperty::Scale, ImVec2{2.0F, 2.0F}, {0.1F, easing::linear})
        .then()
        .to(StyleAnimationProperty::Scale, ImVec2{3.0F, 3.0F}, {0.1F, easing::linear});

    state.update(0.1F);
    REQUIRE(state.computed_style().scale().x == Catch::Approx(2.0F));

    state.update(0.05F);
    REQUIRE(state.computed_style().scale().x == Catch::Approx(2.5F));
}

TEST_CASE("widget input requires both node and visual state to accept input", "[Widget][input]") {
    Widget widget("widget");
    InputRouter router;
    router.register_target(widget, {{0.0F, 0.0F}, {10.0F, 10.0F}});

    REQUIRE(widget.accepts_input());
    REQUIRE(router.node_at({5.0F, 5.0F}) == &widget);

    widget.set_input_enabled(false);
    REQUIRE_FALSE(widget.accepts_input());
    REQUIRE(router.node_at({5.0F, 5.0F}) == nullptr);

    widget.set_input_enabled(true);
    widget.set_visible(false);
    REQUIRE_FALSE(widget.accepts_input());

    widget.set_visible(true);
    widget.fade_out();
    REQUIRE_FALSE(widget.accepts_input());
    REQUIRE(router.node_at({5.0F, 5.0F}) == nullptr);
}

TEST_CASE("widget callbacks can prevent container wheel scrolling", "[Widget][input][scroll][regression]") {
    Runtime runtime;
    ui::Surface surface = ui_test::make_surface(runtime);
    auto& widget = surface.root().add<Widget>("scroll-widget");
    widget.set_size({px(180.0F), px(100.0F)});
    widget.set_scrollable(true);
    widget.scroll().set_behaviour(ScrollBehavior::Instant);
    widget.add<BoxWidget>("tall-content", LayoutSize{grow(), px(400.0F)});
    const auto context = ui_test::prepare_surface(surface, {300.0F, 200.0F});
    for (int frame = 0; frame < 3; ++frame) {
        ui_test::draw_surface(surface);
    }
    REQUIRE(widget.scroll().max().y > 0.0F);

    int callbacks = 0;
    widget.on_event(EventType::Scroll, [&callbacks](UiEvent& event) {
        ++callbacks;
        event.prevent_default();
    });
    UiEvent prevented = UiEvent::make(EventType::Scroll);
    prevented.scroll = {0.0F, -1.0F};
    InputRouter::dispatch_to(widget, prevented);
    CHECK(callbacks == 1);
    CHECK_FALSE(prevented.native_input_blocked);
    for (int frame = 0; frame < 3; ++frame) {
        ui_test::draw_surface(surface);
    }
    CHECK(widget.scroll().position().y == Catch::Approx(0.0F));

    widget.on_event(EventType::Scroll, [&callbacks](UiEvent&) { ++callbacks; });
    UiEvent allowed = UiEvent::make(EventType::Scroll);
    allowed.scroll = {0.0F, -1.0F};
    InputRouter::dispatch_to(widget, allowed);
    CHECK(callbacks == 2);
    CHECK(allowed.native_input_blocked);
    for (int frame = 0; frame < 3; ++frame) {
        ui_test::draw_surface(surface);
    }
    CHECK(widget.scroll().position().y > 0.0F);
}

TEST_CASE("styled widgets advance visual state during update", "[Widget][style]") {
    ui_test::ImGuiContext context({160.0F, 120.0F});

    Widget widget("widget");
    widget.style().color(rgb(0, 0, 0));
    widget.animate().to(StyleAnimationProperty::Color, rgb(255, 0, 0), {0.2F});

    widget.update(0.1F);
    const float color_after_update = widget.computed_style().color().get().x;
    REQUIRE(color_after_update == Catch::Approx(0.5F));

    ui_test::draw_node(widget, "style-tick-test");

    REQUIRE(widget.computed_style().color().get().x == Catch::Approx(color_after_update));
}

TEST_CASE("button style transitions reverse from the painted color", "[ButtonWidget][style]") {
    Runtime runtime;
    auto surface = ui_test::make_surface(runtime);
    const auto context = ui_test::prepare_surface(surface, {320.0f, 240.0f});
    auto& button = surface.root().add<ButtonWidget>("", LayoutSize{px(80.0f), px(40.0f)});
    button.set_widget_style(ButtonStyle{.hover_background = rgb(0, 0, 255), .transition = {1.0f}});

    surface.set_theme(Theme{});
    button.style().background_color(rgb(255, 0, 0)).border_thickness(0.0f);

    const auto paints = [](ImU32 color) {
        const auto& lists = ImGui::GetDrawData()->CmdLists;
        for (const auto* list : lists) {
            for (const auto& vertex : list->VtxBuffer) {
                if (vertex.col == color) return true;
            }
        }
        return false;
    };

    ui_test::draw_surface(surface, 0.0f);
    REQUIRE(paints(IM_COL32(255, 0, 0, 255)));
    auto move = ui_test::pointer_event(EventType::PointerMove, ui_test::center(button.layout().visual_rect()));
    surface.dispatch(move);
    REQUIRE(button.input_state().hovered);
    ui_test::draw_surface(surface, 0.5f);
    CHECK(paints(IM_COL32(128, 0, 128, 255)));

    auto leave = ui_test::pointer_event(EventType::PointerMove, {310.0f, 230.0f});
    surface.dispatch(leave);
    REQUIRE_FALSE(button.input_state().hovered);
    ui_test::draw_surface(surface, 0.5f);
    CHECK(paints(IM_COL32(191, 0, 64, 255)));
    ui_test::draw_surface(surface, 0.5f);
    CHECK(paints(IM_COL32(255, 0, 0, 255)));
}

TEST_CASE("idle text inputs leave frame color animations on the base timeline", "[TextInputWidget][style]") {
    Runtime runtime;
    auto surface = ui_test::make_surface(runtime);
    const auto context = ui_test::prepare_surface(surface, {320.0f, 240.0f});
    auto& input = surface.root().add<TextInputWidget>();
    input.frame().style().background_color(rgb(255, 0, 0));
    ui_test::draw_surface(surface, 0.0f);

    input.frame().animate().to(StyleAnimationProperty::BackgroundColor, rgb(0, 0, 255), {1.0f});
    ui_test::draw_surface(surface, 0.5f);
    const auto& lists = ImGui::GetDrawData()->CmdLists;
    REQUIRE(std::ranges::any_of(lists, [](const ImDrawList* list) {
        return std::ranges::any_of(list->VtxBuffer, [](const ImDrawVert& vertex) {
            return vertex.col == IM_COL32(128, 0, 128, 255);
        });
    }));
}

TEST_CASE("custom context menu rows receive the text-only hover color", "[ContextMenuWidget][style]") {
    Runtime runtime;
    auto surface = ui_test::make_surface(runtime);
    const auto context = ui_test::prepare_surface(surface, {320.0f, 240.0f});
    auto& menu = surface.root().add<ContextMenuWidget>(ContextMenuItems{{
        .label = "custom",
        .build_content = [](Widget& row) { row.add<TextWidget>("custom"); },
    }});
    const Color highlight = rgb(255, 0, 255);
    menu.set_text_only_hover(true).set_widget_style(ContextMenuStyle{.hover_text = highlight});
    menu.open_at({20.0f, 20.0f});
    ui_test::draw_surface(surface, 0.2f);

    const auto& row = static_cast<const Widget&>(*menu.children().front());
    REQUIRE(row.computed_style().color().value != highlight);
    auto move = ui_test::pointer_event(EventType::PointerMove, ui_test::center(row.layout().visual_rect()));
    surface.dispatch(move);
    REQUIRE(row.subtree_input_state().hovered);
    ui_test::draw_surface(surface, 0.0f);
    CHECK(row.computed_style().color().value == highlight);
}

TEST_CASE("context menu clamps its position and fades out", "[ContextMenuWidget]") {
    Runtime runtime;
    ui::Surface surface = ui_test::make_surface(runtime);
    const auto surface_context = ui_test::prepare_surface(surface, {320.0F, 240.0F});

    ContextMenuItems items;
    items.push_back({.label = "item"});
    items.push_back({.label = "second item"});
    auto& menu = surface.root().add<ContextMenuWidget>(std::move(items));

    REQUIRE_FALSE(menu.visible());
    menu.open_at({300.0F, 220.0F});
    ui_test::draw_surface(surface, 0.2F);

    REQUIRE(menu.is_open());
    const Rect menu_rect = menu.layout().visual_rect();
    REQUIRE(menu_rect.valid());
    REQUIRE(menu_rect.min.x >= 0.0F);
    REQUIRE(menu_rect.min.y >= 0.0F);
    REQUIRE(menu_rect.max.x <= 320.0F);
    REQUIRE(menu_rect.max.y <= 240.0F);
    const Rect second_item = menu.children().back()->layout().visual_rect();
    CHECK(surface.input_router().node_at(ui_test::center(second_item)) == menu.children().back().get());

    ImGui::GetIO().MousePos = ui_test::center(second_item);
    ui_test::draw_surface(surface, 0.01F);

    menu.set_hover_close_delay(2.0f);
    const auto inside = ui_test::center(second_item);
    const ImVec2 outside{0.0f, 0.0f};
    ImGui::GetIO().MousePos = outside;
    ui_test::draw_surface(surface, 1.5f);
    REQUIRE(menu.is_open());

    ImGui::GetIO().MousePos = inside;
    ui_test::draw_surface(surface, 0.1f);
    ImGui::GetIO().MousePos = outside;
    ui_test::draw_surface(surface, 1.5f);
    REQUIRE(menu.is_open());

    ui_test::draw_surface(surface, 0.5f);
    REQUIRE_FALSE(menu.is_open());
    ui_test::draw_surface(surface, 0.2F);
    REQUIRE_FALSE(menu.visible());
}

TEST_CASE("context menu item callbacks can keep the root menu open", "[ContextMenuWidget]") {
    Runtime runtime;
    ui::Surface surface = ui_test::make_surface(runtime);
    const auto surface_context = ui_test::prepare_surface(surface, {320.0F, 240.0F});

    bool callback_called = false;
    ContextMenuItems items;
    items.push_back({
        .label = "keep open",
        .callback = [&callback_called](ContextMenuWidget& menu) {
            callback_called = true;
            menu.cancel_close();
        },
    });
    auto& menu = surface.root().add<ContextMenuWidget>(std::move(items));
    menu.open_at({20.0F, 20.0F});
    ui_test::draw_surface(surface, 0.2F);

    const Rect item_rect = menu.children().front()->layout().visual_rect();
    const ImVec2 item_position = {item_rect.min.x + 4.0F, item_rect.min.y + 4.0F};
    auto down = ui_test::pointer_event(EventType::PointerDown, item_position);
    auto up = ui_test::pointer_event(EventType::PointerUp, item_position);
    REQUIRE(surface.dispatch(down));
    REQUIRE(surface.dispatch(up));

    REQUIRE(callback_called);
    REQUIRE(menu.is_open());
    REQUIRE(menu.visible());
}

TEST_CASE("context menu blocks and closes on outside pointer input", "[ContextMenuWidget]") {
    Runtime runtime;
    ui::Surface surface = ui_test::make_surface(runtime);
    const auto surface_context = ui_test::prepare_surface(surface, {320.0F, 240.0F});

    int click_count = 0;
    auto& button = surface.root().add<ButtonWidget>("under menu", LayoutSize{px(100.0F), px(32.0F)});
    button.set_layout({
        .size = {px(100.0F), px(32.0F)},
        .placement = {.offset = {8.0F, 8.0F}},
        .in_flow = false,
    });
    button.on_click([&click_count] { ++click_count; });

    ContextMenuItems items;
    items.push_back({.label = "item"});
    auto& menu = surface.root().add<ContextMenuWidget>(std::move(items));
    menu.open_at({160.0F, 120.0F});
    ui_test::draw_surface(surface, 0.2F);

    auto down = ui_test::pointer_event(EventType::PointerDown, {20.0F, 20.0F});
    auto up = ui_test::pointer_event(EventType::PointerUp, {20.0F, 20.0F});
    REQUIRE(surface.dispatch(down));
    REQUIRE(surface.dispatch(up));
    REQUIRE_FALSE(menu.is_open());
    REQUIRE(click_count == 0);

    ui_test::draw_surface(surface, 0.2F);
    REQUIRE_FALSE(menu.visible());
}

TEST_CASE("context menu opens a submenu when its parent is hovered", "[ContextMenuWidget]") {
    Runtime runtime;
    ui::Surface surface = ui_test::make_surface(runtime);
    const auto surface_context = ui_test::prepare_surface(surface, {480.0F, 240.0F});

    ContextMenuItems children;
    children.push_back({.label = "child"});
    ContextMenuItems items;
    items.push_back({.label = "parent", .children = std::move(children)});
    auto& menu = surface.root().add<ContextMenuWidget>(std::move(items));
    menu.open_at({20.0F, 20.0F});
    ui_test::draw_surface(surface, 0.2F);

    const Rect item_rect = menu.children().front()->layout().visual_rect();
    const ImVec2 item_position = {item_rect.min.x + 4.0F, item_rect.min.y + 4.0F};
    auto move = ui_test::pointer_event(EventType::PointerMove, item_position);
    surface.dispatch(move);
    ImGui::GetIO().MousePos = item_position;
    ui_test::draw_surface(surface, 0.2F);

    auto* submenu = dynamic_cast<ContextMenuWidget*>(menu.children()[1].get());
    REQUIRE(submenu != nullptr);
    REQUIRE(submenu->visible());
    auto cross_gap = ui_test::pointer_event(
        EventType::PointerMove, {(item_rect.max.x + submenu->layout().visual_rect().min.x) * 0.5F, item_rect.min.y + 4.0F}
    );
    surface.dispatch(cross_gap);
    REQUIRE(submenu->is_open());

    auto enter_submenu = ui_test::pointer_event(
        EventType::PointerMove, {submenu->layout().visual_rect().min.x + 4.0F, submenu->layout().visual_rect().min.y + 4.0F}
    );
    surface.dispatch(enter_submenu);
    REQUIRE(submenu->is_open());

    auto leave_item = ui_test::pointer_event(
        EventType::PointerMove, {menu.layout().visual_rect().min.x + 1.0F, menu.layout().visual_rect().min.y + 1.0F}
    );
    surface.dispatch(leave_item);
    ImGui::GetIO().MousePos = leave_item.position;
    ui_test::draw_surface(surface, 1.0f);
    ui_test::draw_surface(surface, 0.0F);
    REQUIRE_FALSE(submenu->is_open());

    move = ui_test::pointer_event(EventType::PointerMove, item_position);
    surface.dispatch(move);
    ImGui::GetIO().MousePos = item_position;
    ui_test::draw_surface(surface, 0.2F);
    REQUIRE(submenu->is_open());

    ImGui::GetIO().MousePos = {460.0F, 220.0F};
    ui_test::draw_surface(surface, 1.0f);
    REQUIRE_FALSE(submenu->is_open());
    REQUIRE_FALSE(menu.is_open());
}

TEST_CASE("virtual rows expand and collapse independently", "[layout][virtual-layout]") {
    Runtime runtime;
    ui::Surface surface = ui_test::make_surface(runtime);
    auto& list = surface.root().add<VirtualLayout>("virtual-list", 24.0F);
    list.set_size({px(180.0F), px(72.0F)});
    list.set_items(100000, [&list, &surface](size_t index) -> Node& {
        auto& row = list.add<ButtonWidget>(std::to_string(index), LayoutSize{grow(), px(24.0F)});
        row.on_click([&list, index] { list.set_extra_offset(index, list.extra_offset(index) == 0.0F ? 64.0F : 0.0F); });
        return row;
    });
    REQUIRE(list.children().empty());

    const auto surface_context = ui_test::prepare_surface(surface, {240.0F, 180.0F});
    ui_test::draw_surface(surface);
    ui_test::draw_surface(surface);
    REQUIRE(list.children().size() < 10);
    REQUIRE(list.children().size() >= 2);
    Node* first = list.children()[0].get();
    Node* second = list.children()[1].get();

    UiEvent click = UiEvent::make(EventType::Click);
    InputRouter::dispatch_to(*first, click);
    REQUIRE(list.extra_offset(0) == 64.0F);
    InputRouter::dispatch_to(*second, click);
    REQUIRE(list.extra_offset(1) == 64.0F);
    InputRouter::dispatch_to(*first, click);
    REQUIRE(list.extra_offset(0) == 0.0F);
    REQUIRE(list.extra_offset(1) == 64.0F);
}

TEST_CASE("dropdown closing body blocks underlying input without selecting rows", "[DropdownWidget][fade][regression]") {
    Runtime runtime;
    ui::Surface surface = ui_test::make_surface(runtime);
    std::string value = "first";
    int changes = 0;
    int underlying_clicks = 0;
    auto& underlying = surface.root().add<ButtonWidget>("underlying");
    underlying.on_click([&underlying_clicks] { ++underlying_clicks; });
    auto& dropdown = surface.root().add<DropdownWidget>(
        value, std::vector<DropdownOption>{{"first", "first"}, {"second", "second"}}, "", LabelPlacement::Above, "fading"
    );
    dropdown.set_size({px(180.0F), px(32.0F)});
    dropdown.on_change([&changes] { ++changes; });
    const auto surface_context = ui_test::prepare_surface(surface, {400.0F, 300.0F});
    ui_test::draw_surface(surface);
    dropdown.open();
    ui_test::draw_surface(surface, 0.2F);
    REQUIRE(dropdown.is_open());
    const ImVec2 position = ui_test::center(dropdown.option_list().children().back()->layout().visual_rect());

    dropdown.close();
    dropdown.open();
    REQUIRE(dropdown.is_open());
    dropdown.close();
    ui_test::draw_surface(surface, 0.01F);
    REQUIRE(dropdown.body().visually_visible());
    REQUIRE(dropdown.body().input_enabled());
    REQUIRE_FALSE(dropdown.option_list().children().back()->accepts_input());
    surface.input_router().register_target(underlying, dropdown.body().layout().visual_rect());
    REQUIRE(surface.input_router().node_at(position) == &dropdown.body());
    auto down = ui_test::pointer_event(EventType::PointerDown, position);
    auto up = ui_test::pointer_event(EventType::PointerUp, position);
    surface.dispatch(down);
    surface.dispatch(up);
    REQUIRE(value == "first");
    REQUIRE(changes == 0);
    REQUIRE(underlying_clicks == 0);

    ui_test::draw_surface(surface, 0.2F);
    ui_test::draw_surface(surface, 0.0F);
    REQUIRE_FALSE(dropdown.body().input_enabled());
    REQUIRE_FALSE(dropdown.body().visually_visible());
    dropdown.open();
    ui_test::draw_surface(surface, 0.2F);
    REQUIRE(dropdown.is_open());
    REQUIRE(dropdown.option_list().children().back()->accepts_input());
}
