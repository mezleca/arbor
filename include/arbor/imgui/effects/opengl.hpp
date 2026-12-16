#pragma once

#include "../../layout/geometry.hpp"

#include <glad/gl.h>
#include <imgui.h>

namespace ui {
    class EffectRegistry;

    struct FramebufferTransform {
        ImVec2 display_position;
        ImVec2 scale;

        ImVec2 apply(ImVec2 point) const {
            return {(point.x - display_position.x) * scale.x, (point.y - display_position.y) * scale.y};
        }
    };

    FramebufferTransform framebuffer_transform();
    GLuint create_opengl_effect_program(const char* vertex_shader, const char* fragment_shader);
    void register_opengl_effects(EffectRegistry& effects);

    class OpenGlFullscreenEffect {
    public:
        OpenGlFullscreenEffect() = default;
        OpenGlFullscreenEffect(const OpenGlFullscreenEffect&) = delete;
        OpenGlFullscreenEffect& operator=(const OpenGlFullscreenEffect&) = delete;

        bool initialize(const char* fragment_shader);

        // release resources before destroying the OpenGL context
        void shutdown();

        bool begin(const ImDrawCmd& command, Rect bounds);
        GLint uniform(const char* name) const;
        GLuint program() const {
            return m_program;
        }

        // use the OpenGL framebuffer's bottom-left origin
        Rect framebuffer_bounds() const;
        float framebuffer_height() const {
            return m_framebuffer_height;
        }

        // copies framebuffer_bounds into captured_texture for a pass that reads prior draw commands.
        bool capture();
        GLuint captured_texture() const;

        static void draw();

    private:
        GLuint m_program = 0;
        GLuint m_vertex_array = 0;
        GLuint m_texture = 0;
        ImVec2 m_texture_size;
        Rect m_bounds;
        float m_framebuffer_height = 0.0f;
    };
} // namespace ui
