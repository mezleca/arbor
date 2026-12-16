#include <arbor/imgui/effects/blur/opengl.hpp>
#include <arbor/imgui/effects/clip/opengl.hpp>

#include <arbor/imgui/effects/blur/blur.hpp>
#include <arbor/imgui/effects/effects.hpp>
#include <arbor/imgui/effects/opengl.hpp>
#include <arbor/imgui/effects/shadow/drop-shadow.hpp>
#include <arbor/imgui/paint-state.hpp>

#include "../texture-cache.hpp"

#include <glad/gl.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

using namespace ui;

enum class BlurPassMode : GLint {
    Filter,
    Backdrop,
    DropShadow,
    ShadowFilter,
};

struct ShadowRaster {
    FramebufferTransform transform;
    ImVec4 bounds;
    int width;
    int height;
    float sigma;
    int radius;
};

struct blurResources {
    GLuint source = 0;
    GLuint ping = 0;
    GLuint framebuffer = 0;
    GLuint vertex_array = 0;
    GLuint program = 0;
    int width = 0;
    int height = 0;
    GLint image = -1;
    GLint original = -1;
    GLint texel = -1;
    GLint direction = -1;
    GLint bounds = -1;
    GLint region = -1;
    GLint rounding = -1;
    GLint radius = -1;
    GLint mode = -1;
    GLint opacity = -1;
    GLint amount = -1;
    GLint shadow_color = -1;
    GLint shadow_offset = -1;
    GLint gaussian_falloff = -1;
    EffectTextureCache<8> shadow_masks;
};

static std::unordered_map<ImGuiContext*, blurResources> resources_by_context;
static blurResources* textures = nullptr;

static bool select_blur_resources() {
    ImGuiContext* context = ImGui::GetCurrentContext();
    if (context == nullptr) {
        textures = nullptr;
        return false;
    }

    textures = &resources_by_context[context];
    return true;
}

static constexpr const char* VERTEX_SHADER = R"(#version 330 core
void main() {
const vec2 positions[3] = vec2[](vec2(-1.0, -1.0), vec2(3.0, -1.0), vec2(-1.0, 3.0));
gl_Position = vec4(positions[gl_VertexID], 0.0, 1.0);
})";

static constexpr const char* FRAGMENT_SHADER = R"(
uniform sampler2D image;
uniform sampler2D original;
uniform vec2 texel;
uniform vec2 direction;
uniform vec4 bounds;
uniform vec4 region;
uniform float rounding;
uniform int radius;
uniform int mode;
uniform float opacity;
uniform float amount;
uniform vec4 shadow_color;
uniform vec2 shadow_offset;
uniform float gaussian_falloff;
out vec4 color;

float rounded_box(vec2 point, vec2 size, float radius) {
vec2 distance = abs(point - size * 0.5) - size * 0.5 + radius;
return length(max(distance, 0.0)) + min(max(distance.x, distance.y), 0.0) - radius;
}

vec4 box_blur(vec2 uv, vec2 step) {
vec2 minimum = (bounds.xy + vec2(0.5)) * texel;
vec2 maximum = max(minimum, (bounds.zw - vec2(0.5)) * texel);
vec4 sum = texture(image, clamp(uv, minimum, maximum));
for (int pair = 0; pair < 32; ++pair) {
    if (pair >= radius / 2) break;
    float distance = float(pair * 2) + 1.5;
    sum += (texture(image, clamp(uv - step * distance, minimum, maximum)) + texture(image, clamp(uv + step * distance, minimum, maximum))) * 2.0;
}

if ((radius & 1) != 0) {
    sum += texture(image, clamp(uv - step * radius, minimum, maximum)) + texture(image, clamp(uv + step * radius, minimum, maximum));
}

return sum / float(radius * 2 + 1);
}

float shadow_alpha(vec2 point, vec2 axis) {
    vec2 lower = (bounds.xy + 0.5) * texel;
    vec2 upper = (bounds.zw - 0.5) * texel;
    vec2 uv = point * texel;
    vec2 step = axis * texel;
    float alpha = texture(image, clamp(uv, lower, upper)).a;
    float total = 1.0;
    // combine adjacent gaussian taps using bilinear sampling
    // compare the fixed weights and offsets in https://github.com/Experience-Monks/glsl-fast-gaussian-blur/blob/master/9.glsl
    for (int i = 1; i <= radius; i += 2) {
        float first_weight = exp2(-float(i * i) * gaussian_falloff);
        float next_weight = i < radius ? exp2(-float((i + 1) * (i + 1)) * gaussian_falloff) : 0.0;
        float pair_weight = first_weight + next_weight;
        vec2 delta = step * (float(i) + next_weight / pair_weight);
        alpha += pair_weight * (texture(image, clamp(uv - delta, lower, upper)).a +
                                texture(image, clamp(uv + delta, lower, upper)).a);
        total += 2.0 * pair_weight;
    }
    return alpha / total;
}

void main() {
if (mode == 3) {
    color = vec4(0.0, 0.0, 0.0, shadow_alpha(gl_FragCoord.xy, direction));
    return;
}
if (mode == 2) {
    vec2 point = gl_FragCoord.xy - shadow_offset;
    if (any(lessThan(point, bounds.xy)) || any(greaterThanEqual(point, bounds.zw))) discard;
    color = vec4(shadow_color.rgb, shadow_color.a * shadow_alpha(point, vec2(0.0, 1.0)) * clip_coverage());
    return;
}

vec2 uv = gl_FragCoord.xy * texel;
if (mode == 0) {
    color = box_blur(uv, texel * direction);
    return;
}

vec4 blurred = mix(texture(original, uv), texture(image, uv), amount);

vec2 point = gl_FragCoord.xy - region.xy;
if (rounded_box(point, region.zw, rounding) > 0.0) discard;
color = vec4(blurred.rgb, blurred.a * opacity * clip_coverage());
})";

static bool initialize_blur_program() {
    const std::string fragment = std::string{"#version 330 core\n"} + CLIP_GLSL + FRAGMENT_SHADER;
    textures->program = create_opengl_effect_program(VERTEX_SHADER, fragment.c_str());
    if (textures->program == 0) {
        return false;
    }

    textures->image = glGetUniformLocation(textures->program, "image");
    textures->original = glGetUniformLocation(textures->program, "original");
    textures->texel = glGetUniformLocation(textures->program, "texel");
    textures->direction = glGetUniformLocation(textures->program, "direction");
    textures->bounds = glGetUniformLocation(textures->program, "bounds");
    textures->region = glGetUniformLocation(textures->program, "region");
    textures->rounding = glGetUniformLocation(textures->program, "rounding");
    textures->radius = glGetUniformLocation(textures->program, "radius");
    textures->mode = glGetUniformLocation(textures->program, "mode");
    textures->opacity = glGetUniformLocation(textures->program, "opacity");
    textures->amount = glGetUniformLocation(textures->program, "amount");
    textures->shadow_color = glGetUniformLocation(textures->program, "shadow_color");
    textures->shadow_offset = glGetUniformLocation(textures->program, "shadow_offset");
    textures->gaussian_falloff = glGetUniformLocation(textures->program, "gaussian_falloff");
    return true;
}

static void create_texture(GLuint& texture, int width, int height) {
    bind_effect_texture(texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
}

static bool prepare_blur_targets(int width, int height) {
    if (textures->program == 0 && !initialize_blur_program()) {
        return false;
    }

    if (textures->width == width && textures->height == height) {
        return true;
    }

    create_texture(textures->source, width, height);
    create_texture(textures->ping, width, height);

    if (textures->framebuffer == 0) glGenFramebuffers(1, &textures->framebuffer);
    if (textures->vertex_array == 0) glGenVertexArrays(1, &textures->vertex_array);

    GLint framebuffer = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, textures->framebuffer);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures->source, 0);
    const bool complete = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(framebuffer));
    textures->width = complete ? width : 0;
    textures->height = complete ? height : 0;
    return complete;
}

static void bind_blur_program(int width, int height, ImVec4 bounds) {
    glUseProgram(textures->program);
    glBindVertexArray(textures->vertex_array);
    glActiveTexture(GL_TEXTURE0);
    glUniform1i(textures->image, 0);
    glUniform2f(textures->texel, 1.0F / static_cast<float>(width), 1.0F / static_cast<float>(height));
    glUniform4f(textures->bounds, bounds.x, bounds.y, bounds.z, bounds.w);
}

static void draw_blur_pass(GLuint input, GLuint output) {
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, output, 0);
    glBindTexture(GL_TEXTURE_2D, input);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

static std::array<int, 3> gaussian_box_widths(int sigma) {
    constexpr int passes = 3;
    // three integer box widths approximate the requested gaussian standard deviation.
    int lower = static_cast<int>(std::floor(std::sqrt((12.0 * sigma * sigma / passes) + 1.0)));
    if (lower % 2 == 0) --lower;

    const int upper = lower + 2;
    const int lower_count = static_cast<int>(std::round(
        ((12.0 * sigma * sigma) - (passes * lower * lower) - (4.0 * passes * lower) - (3.0 * passes)) / ((-4.0 * lower) - 4.0)
    ));

    return {
        lower_count > 0 ? lower : upper,
        lower_count > 1 ? lower : upper,
        lower_count > 2 ? lower : upper,
    };
}

static GLuint blur_backdrop(int width, int height, int sigma, ImVec4 bounds) {
    const std::array<int, 3> widths = gaussian_box_widths(sigma);
    const int left = std::clamp(static_cast<int>(std::floor(bounds.x)) - 1, 0, width);
    const int right = std::clamp(static_cast<int>(std::ceil(bounds.z)) + 1, 0, width);
    const int bottom = std::clamp(static_cast<int>(std::floor(bounds.y)) - 1, 0, height);
    const int top = std::clamp(static_cast<int>(std::ceil(bounds.w)) + 1, 0, height);
    glEnable(GL_SCISSOR_TEST);
    glScissor(left, bottom, right - left, top - bottom);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, textures->framebuffer);
    glDisable(GL_BLEND);
    bind_blur_program(width, height, bounds);
    glUniform1i(textures->mode, static_cast<GLint>(BlurPassMode::Filter));
    GLuint input = textures->source;
    GLuint output = textures->ping;

    for (const ImVec2 axis : {ImVec2{1.0f, 0.0f}, ImVec2{0.0f, 1.0f}}) {
        glUniform2f(textures->direction, axis.x, axis.y);
        for (const int window : widths) {
            glUniform1i(textures->radius, window / 2);
            draw_blur_pass(input, output);
            std::swap(input, output);
        }
    }

    return input;
}

static ImVec4 framebuffer_clip(ImVec4 clip, const FramebufferTransform& transform, int height) {
    const ImVec2 minimum = transform.apply({clip.x, clip.y});
    const ImVec2 maximum = transform.apply({clip.z, clip.w});
    return {minimum.x, height - maximum.y, maximum.x, height - minimum.y};
}

static ImVec4 intersect_bounds(ImVec4 a, ImVec4 b) {
    return {std::max(a.x, b.x), std::max(a.y, b.y), std::min(a.z, b.z), std::min(a.w, b.w)};
}

static bool set_scissor(ImVec4 bounds) {
    if (!(bounds.z > bounds.x && bounds.w > bounds.y)) return false;

    const int left = static_cast<int>(std::floor(bounds.x));
    const int bottom = static_cast<int>(std::floor(bounds.y));
    glScissor(left, bottom, static_cast<int>(std::ceil(bounds.z)) - left, static_cast<int>(std::ceil(bounds.w)) - bottom);
    return true;
}

static void render_backdrop_blur(void*, const ImDrawList*, const ImDrawCmd* command, const void* payload) {
    const auto* region = static_cast<const BlurRegion*>(payload);

    if (region == nullptr || !select_blur_resources()) {
        return;
    }

    GLint viewport[4]{};
    GLint framebuffer = 0;

    glGetIntegerv(GL_VIEWPORT, viewport);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);

    const int width = viewport[2];
    const int height = viewport[3];

    if (width <= 0 || height <= 0 || !prepare_blur_targets(width, height)) {
        return;
    }

    const FramebufferTransform transform = framebuffer_transform();
    const Rect& output = region->output;
    const ImVec4 sample_bounds = framebuffer_clip({output.min.x, output.min.y, output.max.x, output.max.y}, transform, height);
    const ImVec4 viewport_bounds{0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)};
    const ImVec4 clip = intersect_bounds(viewport_bounds, framebuffer_clip(command->ClipRect, transform, height));
    const ImVec4 output_bounds = intersect_bounds(sample_bounds, clip);
    if (output_bounds.z <= output_bounds.x || output_bounds.w <= output_bounds.y) return;

    const int sample_left = std::clamp(static_cast<int>(std::floor(sample_bounds.x)) - 1, 0, width);
    const int sample_right = std::clamp(static_cast<int>(std::ceil(sample_bounds.z)) + 1, 0, width);
    const int sample_bottom = std::clamp(static_cast<int>(std::floor(sample_bounds.y)) - 1, 0, height);
    const int sample_top = std::clamp(static_cast<int>(std::ceil(sample_bounds.w)) + 1, 0, height);
    // each backdrop reads the current framebuffer before its own node is drawn.
    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(framebuffer));
    glBindTexture(GL_TEXTURE_2D, textures->source);
    glCopyTexSubImage2D(
        GL_TEXTURE_2D, 0, sample_left, sample_bottom, sample_left, sample_bottom, sample_right - sample_left,
        sample_top - sample_bottom
    );
    const GLuint blurred = blur_backdrop(width, height, region->strength, sample_bounds);

    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(framebuffer));
    set_scissor(output_bounds);
    glUniform1i(textures->original, 1);
    const float region_width = sample_bounds.z - sample_bounds.x;
    const float region_height = sample_bounds.w - sample_bounds.y;
    glUniform4f(textures->region, sample_bounds.x, sample_bounds.y, region_width, region_height);
    glUniform1f(
        textures->rounding,
        std::min(region->rounding * std::min(transform.scale.x, transform.scale.y), std::min(region_width, region_height) * 0.5F)
    );
    glUniform1f(textures->opacity, region->opacity);
    glUniform1f(textures->amount, static_cast<float>(region->strength) / (static_cast<float>(region->strength) + 4.0F));
    glUniform1i(textures->mode, static_cast<GLint>(BlurPassMode::Backdrop));
    glBindTexture(GL_TEXTURE_2D, blurred);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, textures->source);

    const bool rounded_clip = apply_opengl_clip(textures->program);
    if (region->opacity < 1.0f || rounded_clip) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    } else {
        glDisable(GL_BLEND);
    }

    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDisable(GL_SCISSOR_TEST);
    glActiveTexture(GL_TEXTURE0);
}

static void replay_shadow_source(
    const ImDrawList& list, const ImDrawCmd& command, unsigned int index_count, ImVec4 bounds,
    const FramebufferTransform& transform, int height
) {
    const unsigned int end = command.IdxOffset + index_count;
    for (const ImDrawCmd* draw = &command + 1; draw != list.CmdBuffer.end() && draw->IdxOffset < end; ++draw) {
        if (draw->UserCallback != nullptr || draw->ElemCount == 0 ||
            !set_scissor(intersect_bounds(bounds, framebuffer_clip(draw->ClipRect, transform, height)))) {
            continue;
        }

        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(draw->GetTexID()));
        glDrawElementsBaseVertex(
            GL_TRIANGLES, static_cast<GLsizei>(std::min(draw->ElemCount, end - draw->IdxOffset)),
            sizeof(ImDrawIdx) == 2 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT,
            reinterpret_cast<const void*>(static_cast<uintptr_t>(draw->IdxOffset) * sizeof(ImDrawIdx)),
            static_cast<GLint>(draw->VtxOffset)
        );
    }
}

static std::optional<std::size_t>
shadow_cache_key(const ImDrawList& list, const ImDrawCmd& command, const DropShadowRegion& shadow, const ShadowRaster& raster) {
    // cap each retained mask at 512 KiB (RGBA8)
    const ImVec4 bounds = raster.bounds;
    if (bounds.z - bounds.x > 512 || bounds.w - bounds.y > 256) return std::nullopt;

    const ImTextureData* atlas = ImGui::GetIO().Fonts->TexData;
    if (atlas == nullptr) return std::nullopt;

    std::size_t key = 0;
    const auto hash_bytes = [&key](const void* bytes, std::size_t length) {
        const auto hash = std::hash<std::string_view>{}({static_cast<const char*>(bytes), length});
        key ^= hash + 0x9e3779b97f4a7c15ULL + (key << 6) + (key >> 2);
    };
    const auto hash_value = [&hash_bytes](const auto& value) { hash_bytes(&value, sizeof(value)); };

    const unsigned int end = command.IdxOffset + shadow.index_count;
    for (const ImDrawCmd* draw = &command + 1; draw != list.CmdBuffer.end() && draw->IdxOffset < end; ++draw) {
        if (draw->UserCallback != nullptr || draw->ElemCount == 0) continue;
        // cache atlas glyphs only: other textures can change without changing their handles
        if (draw->TexRef._TexData != atlas) return std::nullopt;

        hash_value(draw->ClipRect);
        hash_value(static_cast<int>(draw->VtxOffset) - shadow.first_vertex);
        hash_value(std::min(draw->ElemCount, end - draw->IdxOffset));
    }

    GLint sampler = 0;
    glGetIntegeri_v(GL_SAMPLER_BINDING, 0, &sampler);
    hash_value(sampler);
    hash_value(atlas->UniqueID);
    hash_value(atlas->TexID);
    hash_value(raster.transform.display_position);
    hash_value(raster.transform.scale);
    hash_value(bounds);
    hash_value(raster.sigma);
    hash_value(raster.height);
    for (const RoundedClip* clip = active_opengl_clip(); clip != nullptr; clip = clip->parent) {
        hash_value(clip->rect.min);
        hash_value(clip->rect.max);
        hash_value(clip->rounding);
    }
    hash_bytes(list.IdxBuffer.Data + command.IdxOffset, shadow.index_count * sizeof(ImDrawIdx));
    hash_bytes(list.VtxBuffer.Data + shadow.first_vertex, (shadow.end_vertex - shadow.first_vertex) * sizeof(ImDrawVert));

    // color and offset belong to compositing and do not change the mask
    return key;
}

static bool rasterize_shadow_mask(
    const ImDrawList& list, const ImDrawCmd& command, unsigned int index_count, const ShadowRaster& raster, EffectTexture* cached,
    std::size_t key
) {
    if (!prepare_blur_targets(raster.width, raster.height)) return false;

    GLint framebuffer = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, textures->framebuffer);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures->source, 0);
    glEnable(GL_SCISSOR_TEST);
    set_scissor(raster.bounds);
    constexpr GLfloat transparent[4]{};
    glClearBufferfv(GL_COLOR, 0, transparent);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    // replay the source with imgui's active shader and uploaded buffers
    replay_shadow_source(list, command, index_count, raster.bounds, raster.transform, raster.height);

    glBindSampler(0, 0);
    bind_blur_program(raster.width, raster.height, raster.bounds);
    glUniform1i(textures->radius, raster.radius);
    if (raster.radius > 0) {
        set_scissor(raster.bounds);
        glDisable(GL_BLEND);
        // log2(e) / 2 converts the gaussian exponent to exp2
        glUniform1f(textures->gaussian_falloff, 0.7213475f / (raster.sigma * raster.sigma));
        glUniform1i(textures->mode, static_cast<GLint>(BlurPassMode::ShadowFilter));
        glUniform2f(textures->direction, 1.0f, 0.0f);
        draw_blur_pass(textures->source, textures->ping);

        // finish cached masks now so a cache hit needs only compositing
        if (cached != nullptr) {
            glUniform2f(textures->direction, 0.0f, 1.0f);
            draw_blur_pass(textures->ping, textures->source);
        }
    }

    if (cached != nullptr) {
        const ImVec4 bounds = raster.bounds;
        cached->capture(
            key, textures->framebuffer, static_cast<int>(bounds.x), static_cast<int>(bounds.y),
            static_cast<int>(bounds.z - bounds.x), static_cast<int>(bounds.w - bounds.y)
        );
    }
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(framebuffer));
    return true;
}

static void render_drop_shadow(void*, const ImDrawList* list, const ImDrawCmd* command, const void* payload) {
    const auto& shadow = *static_cast<const DropShadowRegion*>(payload);
    if (shadow.index_count == 0 || shadow.first_vertex == shadow.end_vertex) return;

    const ImDrawData* data = ImGui::GetDrawData();
    if (data == nullptr || !select_blur_resources()) return;

    const FramebufferTransform transform{data->DisplayPos, data->FramebufferScale};
    const int width = static_cast<int>(data->DisplaySize.x * transform.scale.x);
    const int height = static_cast<int>(data->DisplaySize.y * transform.scale.y);
    if (width <= 0 || height <= 0) return;

    const ImVec4 viewport_bounds{0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)};
    // read final vertices after retained-mode transforms have been applied
    const ImVec2 first = list->VtxBuffer[shadow.first_vertex].pos;
    ImVec4 bounds{first.x, first.y, first.x, first.y};
    for (int index = shadow.first_vertex + 1; index < shadow.end_vertex; ++index) {
        const ImVec2 point = list->VtxBuffer[index].pos;
        bounds = {
            std::min(bounds.x, point.x), std::min(bounds.y, point.y), std::max(bounds.z, point.x), std::max(bounds.w, point.y)
        };
    }
    const ImVec4 source_bounds = intersect_bounds(framebuffer_clip(bounds, transform, height), viewport_bounds);
    if (source_bounds.z <= source_bounds.x || source_bounds.w <= source_bounds.y) return;

    const float framebuffer_blur = shadow.blur * std::min(transform.scale.x, transform.scale.y);
    const float sigma = std::clamp(framebuffer_blur, 0.0f, 64.0f);
    const int radius = sigma >= 0.25f ? static_cast<int>(std::ceil(3.0f * sigma)) : 0;
    const float padding = static_cast<float>(radius + 1);
    const ImVec4 mask_bounds = intersect_bounds(
        {std::floor(source_bounds.x) - padding, std::floor(source_bounds.y) - padding, std::ceil(source_bounds.z) + padding,
         std::ceil(source_bounds.w) + padding},
        viewport_bounds
    );
    const ImVec2 offset{shadow.offset.x * transform.scale.x, -shadow.offset.y * transform.scale.y};
    const ImVec4 output_bounds = intersect_bounds(
        {mask_bounds.x + offset.x, mask_bounds.y + offset.y, mask_bounds.z + offset.x, mask_bounds.w + offset.y},
        intersect_bounds(framebuffer_clip(command->ClipRect, transform, height), viewport_bounds)
    );
    if (output_bounds.z <= output_bounds.x || output_bounds.w <= output_bounds.y) return;

    const ShadowRaster raster{transform, mask_bounds, width, height, sigma, radius};
    const auto cache_key = shadow_cache_key(*list, *command, shadow, raster);
    EffectTexture* cached = cache_key ? &textures->shadow_masks.acquire(*cache_key) : nullptr;
    const bool cache_hit = cached != nullptr && cached->matches(*cache_key);

    glActiveTexture(GL_TEXTURE0);
    if (!cache_hit && !rasterize_shadow_mask(*list, *command, shadow.index_count, raster, cached, cache_key.value_or(0))) return;

    ImVec2 composite_offset = offset;
    GLuint mask_texture = radius == 0 ? textures->source : textures->ping;
    if (cached != nullptr) {
        // sample the retained mask in its cropped texture coordinates
        const float mask_width = mask_bounds.z - mask_bounds.x;
        const float mask_height = mask_bounds.w - mask_bounds.y;
        glBindSampler(0, 0);
        bind_blur_program(static_cast<int>(mask_width), static_cast<int>(mask_height), {0.0f, 0.0f, mask_width, mask_height});
        glUniform1i(textures->radius, 0);
        composite_offset = {offset.x + mask_bounds.x, offset.y + mask_bounds.y};
        mask_texture = cached->texture;
    }

    // tint and offset SourceAlpha below the original draw
    // https://www.w3.org/TR/filter-effects-1/#funcdef-filter-drop-shadow
    glEnable(GL_SCISSOR_TEST);
    set_scissor(output_bounds);
    glEnable(GL_BLEND);
    glUniform1i(textures->mode, static_cast<GLint>(BlurPassMode::DropShadow));
    glUniform2f(textures->shadow_offset, composite_offset.x, composite_offset.y);
    glUniform4f(textures->shadow_color, shadow.color.x, shadow.color.y, shadow.color.z, shadow.color.w);
    apply_opengl_clip(textures->program);
    glBindTexture(GL_TEXTURE_2D, mask_texture);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

static bool initialize_blur_effect(void*) {
    return GLAD_GL_VERSION_3_3 && select_blur_resources();
}

static void shutdown_blur_effect(void*) {
    if (!select_blur_resources()) {
        return;
    }

    if (textures->program != 0) glDeleteProgram(textures->program);
    if (textures->vertex_array != 0) glDeleteVertexArrays(1, &textures->vertex_array);
    if (textures->framebuffer != 0) glDeleteFramebuffers(1, &textures->framebuffer);
    if (textures->source != 0) glDeleteTextures(1, &textures->source);
    if (textures->ping != 0) glDeleteTextures(1, &textures->ping);
    textures->shadow_masks.shutdown();

    resources_by_context.erase(ImGui::GetCurrentContext());
    textures = nullptr;
}

void ui::register_opengl_blur(EffectRegistry& effects) {
    effects.register_effect<BlurRegion>(
        EffectSlot::Blur, {.render = render_backdrop_blur, .initialize = initialize_blur_effect, .shutdown = shutdown_blur_effect}
    );
    effects.register_effect<DropShadowRegion>(EffectSlot::DropShadow, {.render = render_drop_shadow});
}
