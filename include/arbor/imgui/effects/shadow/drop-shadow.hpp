#pragma once

#include <imgui.h>

namespace ui {
    struct DropShadowRegion {
        ImVec2 offset;
        float blur;
        ImVec4 color;
        int first_vertex = 0;
        int end_vertex = 0;
        unsigned int index_count = 0;
    };
} // namespace ui
