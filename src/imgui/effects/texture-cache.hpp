#pragma once

#include <glad/gl.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace ui {
    inline void bind_effect_texture(GLuint& texture) {
        if (texture == 0) glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }

    struct EffectTexture {
        std::size_t key = 0;
        GLuint texture = 0;
        uint64_t last_use = 0;

        bool matches(std::size_t candidate) const {
            return texture != 0 && key == candidate;
        }

        void capture(std::size_t candidate, GLuint framebuffer, GLint x, GLint y, GLsizei width, GLsizei height) {
            GLint previous = 0;
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previous);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
            bind_effect_texture(texture);
            glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, x, y, width, height, 0);
            glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(previous));
            key = candidate;
        }
    };

    template <std::size_t Capacity>
    class EffectTextureCache {
    public:
        EffectTextureCache() = default;
        EffectTextureCache(const EffectTextureCache&) = delete;
        EffectTextureCache& operator=(const EffectTextureCache&) = delete;

        EffectTexture& acquire(std::size_t key) {
            auto found = std::ranges::find_if(m_entries, [key](const EffectTexture& entry) { return entry.matches(key); });
            if (found == m_entries.end()) found = std::ranges::min_element(m_entries, {}, &EffectTexture::last_use);

            found->last_use = ++m_use;
            return *found;
        }

        void shutdown() {
            for (auto& entry : m_entries) {
                if (entry.texture != 0) glDeleteTextures(1, &entry.texture);
                entry = {};
            }
        }

    private:
        std::array<EffectTexture, Capacity> m_entries{};
        uint64_t m_use = 0;
    };
} // namespace ui
