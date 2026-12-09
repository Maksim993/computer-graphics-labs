#include "application.hpp"

#include <cmath>
#include <array>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include <stb_image.h>

#include <imgui.h>

#define GLM_FORCE_RADIANS
#define GLM_FORCE_DEPTH_ZERO_TO_ONE
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace application {

namespace {


struct Vertex { glm::vec3 position; glm::vec3 normal; glm::vec2 uv; };
struct SceneData {
    glm::mat4 view_projection;
    glm::vec4 camera_position;
    glm::vec4 ambient;
    glm::vec4 directional_direction;
    glm::vec4 directional_color;
    glm::ivec4 light_counts;
    glm::mat4 light_view_projection;
    glm::vec4 shadow_settings;
};
struct ModelData {
    glm::mat4 transform;
    glm::mat4 normal_transform;
    glm::vec4 albedo_shininess;
    glm::vec4 specular_color;
};
struct EffectData {
    int enabled;
    float time;
    float strength;
    float speed;
};
struct PointGpu { glm::vec4 position; glm::vec4 color_intensity; };
struct SpotGpu {
    glm::vec4 position;
    glm::vec4 direction_inner;
    glm::vec4 color_intensity;
    glm::vec4 outer_cos;
};
struct PointLight {
    glm::vec3 position{2.0f, 1.0f, 2.0f};
    glm::vec3 color{1.0f, 0.55f, 0.25f};
    float intensity = 5.0f;
};
struct SpotLight {
    glm::vec3 position{-2.0f, 3.0f, 2.0f};
    glm::vec3 direction{0.5f, -1.0f, -0.5f};
    glm::vec3 color{0.35f, 0.65f, 1.0f};
    float intensity = 12.0f;
    float inner_angle = 15.0f;
    float outer_angle = 25.0f;
};
constexpr size_t max_lights = 16;
std::vector<PointLight> point_lights{PointLight{}};
std::vector<SpotLight> spot_lights{SpotLight{}};
std::vector<Vertex> cube_vertices;
std::vector<uint16_t> cube_indices;

void generateCube() {
    constexpr glm::vec3 corners[] = {
        {-1,-1,-1}, {1,-1,-1}, {1,1,-1}, {-1,1,-1},
        {-1,-1, 1}, {1,-1, 1}, {1,1, 1}, {-1,1, 1}
    };
    constexpr uint16_t faces[][4] = {
        {0,3,2,1}, {4,5,6,7}, {0,4,7,3},
        {1,2,6,5}, {0,1,5,4}, {3,7,6,2}
    };
    for (const auto& face : faces) {
        const glm::vec3 normal = glm::normalize(glm::cross(
            corners[face[1]] - corners[face[0]],
            corners[face[2]] - corners[face[0]]));
        const uint16_t base = static_cast<uint16_t>(cube_vertices.size());
        constexpr glm::vec2 face_uv[] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
        for (size_t i = 0; i < 4; ++i) {
            cube_vertices.push_back({corners[face[i]], normal, face_uv[i]});
        }
        constexpr uint16_t order[] = {0, 1, 2, 0, 2, 3};
        for (uint16_t offset : order)
            cube_indices.push_back(static_cast<uint16_t>(base + offset));
    }
}

// Vulkan ресурсы 
VkBuffer vertex_buffer = VK_NULL_HANDLE;
VmaAllocation vertex_buffer_allocation = VK_NULL_HANDLE;

VkBuffer index_buffer = VK_NULL_HANDLE;
VmaAllocation index_buffer_allocation = VK_NULL_HANDLE;

VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
VkPipeline pipeline = VK_NULL_HANDLE;
VkPipeline shadow_pipeline = VK_NULL_HANDLE;
constexpr uint32_t shadow_size = 2048;
VkFormat shadow_format = VK_FORMAT_UNDEFINED;
VkImage shadow_image = VK_NULL_HANDLE;
VmaAllocation shadow_allocation = VK_NULL_HANDLE;
VkImageView shadow_view = VK_NULL_HANDLE;
VkSampler shadow_sampler = VK_NULL_HANDLE;
bool shadow_initialized = false;
bool shadows_enabled = true;
float shadow_extent = 10.0f;
float shadow_bias = 1.25f;
float shadow_slope_bias = 1.75f;
VkDescriptorSetLayout scene_layout = VK_NULL_HANDLE;
VkDescriptorSetLayout model_layout = VK_NULL_HANDLE;
VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
VkDescriptorSet scene_set = VK_NULL_HANDLE;
std::array<VkDescriptorSet, 3> material_sets{};
VkBuffer scene_buffer = VK_NULL_HANDLE, model_buffer = VK_NULL_HANDLE;
VkBuffer point_buffer = VK_NULL_HANDLE, spot_buffer = VK_NULL_HANDLE;
VmaAllocation scene_allocation = VK_NULL_HANDLE, model_allocation = VK_NULL_HANDLE;
VmaAllocation point_allocation = VK_NULL_HANDLE, spot_allocation = VK_NULL_HANDLE;
VkDeviceSize model_stride = 0;
VkCommandPool upload_pool = VK_NULL_HANDLE;
VkSampler texture_sampler = VK_NULL_HANDLE;
struct Texture {
    VkImage image = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
};
std::vector<Texture> textures;
int cube_material = 0;
int floor_material = 1;
bool effect_enabled = false;
float effect_strength = 0.045f;
float effect_speed = 2.0f;
constexpr const char* material_names[] = {"Bricks", "Wood", "Circuit"};


glm::vec3 object_position{0.0f, 0.0f, 0.0f};
glm::vec3 object_rotation{0.0f, 0.0f, 0.0f};
glm::vec3 object_scale{1.0f, 1.0f, 1.0f};

glm::vec3 albedo{1.0f};
glm::vec3 specular_color{1.0f};
float shininess = 32.0f;
glm::vec3 ambient_color{0.13f, 0.13f, 0.17f};
glm::vec3 directional_direction{-0.5f, -1.0f, -0.5f};
glm::vec3 directional_color{1.0f, 1.0f, 1.0f};
float directional_intensity = 1.2f;

// Проекция.
int projection_mode = 0; // 0 = Perspective, 1 = Orthographic
float fov_deg = 60.0f;
float ortho_size = 3.0f;
float near_plane = 0.1f;
float far_plane = 100.0f;

// Анимация.
bool animation_playing = true;
float animation_speed = 1.0f;
float animation_time = 0.0f;

// Сложная 3D-траектория: меняющийся по радиусу винтовой путь.
bool trajectory_enabled = true;
float trajectory_radius = 1.25f;
float trajectory_height = 1.25f;
float trajectory_angular_frequency = 1.0f;
float trajectory_vertical_frequency = 1.5f;
float trajectory_phase = 0.0f;

// Автоматическое вращение.
bool auto_rotate = true;
glm::vec3 rotation_speed{20.0f, 45.0f, 25.0f};

// Камера.
glm::vec3 camera_position{7.0f, 5.0f, 10.0f};
float camera_yaw = -35.0f;
float camera_pitch = -26.0f;

constexpr float pi = 3.14159265358979323846f;

// Работа с файлами
std::vector<char> readFile(const std::string& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);

    if (!file) {
        std::cerr << "Failed to open shader file: " << path << '\n';
        return {};
    }

    const std::streamsize size = file.tellg();

    if (size <= 0) {
        std::cerr << "Shader file is empty: " << path << '\n';
        return {};
    }

    std::vector<char> buffer(static_cast<size_t>(size));
    file.seekg(0);
    file.read(buffer.data(), size);

    if (!file) {
        std::cerr << "Failed to read shader file: " << path << '\n';
        return {};
    }

    return buffer;
}

VkShaderModule createShaderModule(VkDevice device, const std::string& path) {
    const auto code = readFile(path);

    if (code.empty() || code.size() % sizeof(uint32_t) != 0) {
        std::cerr << "Invalid SPIR-V file: " << path << '\n';
        return VK_NULL_HANDLE;
    }

    const VkShaderModuleCreateInfo info{
        .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = code.size(),
        .pCode = reinterpret_cast<const uint32_t*>(code.data()),
    };

    VkShaderModule module = VK_NULL_HANDLE;

    if (vkCreateShaderModule(device, &info, nullptr, &module) != VK_SUCCESS) {
        std::cerr << "Failed to create shader module: " << path << '\n';
        return VK_NULL_HANDLE;
    }

    return module;
}

//  Буферы
VkCommandBuffer beginUpload() {
    auto& ctx = graphics::internal::context;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkCommandBufferAllocateInfo info{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = upload_pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1};
    if (vkAllocateCommandBuffers(ctx.device, &info, &cmd) != VK_SUCCESS) return VK_NULL_HANDLE;
    VkCommandBufferBeginInfo begin{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    if (vkBeginCommandBuffer(cmd, &begin) != VK_SUCCESS) {
        vkFreeCommandBuffers(ctx.device, upload_pool, 1, &cmd);
        return VK_NULL_HANDLE;
    }
    return cmd;
}

bool submitUpload(VkCommandBuffer cmd) {
    auto& ctx = graphics::internal::context;
    if (vkEndCommandBuffer(cmd) != VK_SUCCESS) {
        vkFreeCommandBuffers(ctx.device, upload_pool, 1, &cmd);
        return false;
    }
    VkSubmitInfo submit{.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1, .pCommandBuffers = &cmd};
    bool ok = vkQueueSubmit(ctx.graphics_queue, 1, &submit, VK_NULL_HANDLE) == VK_SUCCESS;
    if (ok) ok = vkQueueWaitIdle(ctx.graphics_queue) == VK_SUCCESS;
    vkFreeCommandBuffers(ctx.device, upload_pool, 1, &cmd);
    return ok;
}

bool makeBuffer(VkDeviceSize size, VkBufferUsageFlags usage, bool host_visible,
                VkBuffer& buffer, VmaAllocation& allocation, void** mapped = nullptr) {
    auto& ctx = graphics::internal::context;
    VkBufferCreateInfo info{.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = size, .usage = usage, .sharingMode = VK_SHARING_MODE_EXCLUSIVE};
    VmaAllocationCreateInfo alloc{};
    alloc.flags = host_visible ? VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
        VMA_ALLOCATION_CREATE_MAPPED_BIT : 0;
    alloc.usage = host_visible ? VMA_MEMORY_USAGE_AUTO : VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    VmaAllocationInfo result{};
    if (vmaCreateBuffer(ctx.allocator, &info, &alloc, &buffer, &allocation, &result) != VK_SUCCESS)
        return false;
    if (mapped) *mapped = result.pMappedData;
    return true;
}

bool createBufferWithData(
    VkDeviceSize size,
    VkBufferUsageFlags usage,
    const void* data,
    VkBuffer& out_buffer,
    VmaAllocation& out_allocation
) {
    auto& ctx = graphics::internal::context;

    VkBuffer staging = VK_NULL_HANDLE;
    VmaAllocation staging_allocation = VK_NULL_HANDLE;
    void* mapped = nullptr;
    if (!makeBuffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true,
                    staging, staging_allocation, &mapped)) return false;
    std::memcpy(mapped, data, static_cast<size_t>(size));
    vmaFlushAllocation(ctx.allocator, staging_allocation, 0, size);
    if (!makeBuffer(size, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT, false,
                    out_buffer, out_allocation)) {
        vmaDestroyBuffer(ctx.allocator, staging, staging_allocation);
        return false;
    }
    VkCommandBuffer cmd = beginUpload();
    bool ok = cmd != VK_NULL_HANDLE;
    if (ok) {
        VkBufferCopy copy{0, 0, size};
        vkCmdCopyBuffer(cmd, staging, out_buffer, 1, &copy);
        ok = submitUpload(cmd);
    }
    vmaDestroyBuffer(ctx.allocator, staging, staging_allocation);
    if (!ok) {
        vmaDestroyBuffer(ctx.allocator, out_buffer, out_allocation);
        out_buffer = VK_NULL_HANDLE;
        out_allocation = VK_NULL_HANDLE;
    }
    return ok;
}

bool createWritableBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                          VkBuffer& buffer, VmaAllocation& allocation) {
    auto& ctx = graphics::internal::context;
    VkBufferCreateInfo info{.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = size, .usage = usage, .sharingMode = VK_SHARING_MODE_EXCLUSIVE};
    VmaAllocationCreateInfo alloc{.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT,
        .usage = VMA_MEMORY_USAGE_AUTO};
    return vmaCreateBuffer(ctx.allocator, &info, &alloc, &buffer, &allocation, nullptr) == VK_SUCCESS;
}
void writeBuffer(VmaAllocation allocation, const void* data, size_t size, VkDeviceSize offset = 0) {
    auto& ctx = graphics::internal::context;
    void* mapped = nullptr;
    vmaMapMemory(ctx.allocator, allocation, &mapped);
    std::memcpy(static_cast<char*>(mapped) + offset, data, size);
    vmaFlushAllocation(ctx.allocator, allocation, offset, size);
    vmaUnmapMemory(ctx.allocator, allocation);
}

bool createTexturePixels(const unsigned char* pixels, uint32_t width, uint32_t height) {
    auto& ctx = graphics::internal::context;
    const VkDeviceSize bytes = VkDeviceSize(width) * height * 4;
    VkBuffer staging = VK_NULL_HANDLE;
    VmaAllocation staging_allocation = VK_NULL_HANDLE;
    void* mapped = nullptr;
    if (!makeBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true,
                    staging, staging_allocation, &mapped)) return false;
    std::memcpy(mapped, pixels, static_cast<size_t>(bytes));
    vmaFlushAllocation(ctx.allocator, staging_allocation, 0, bytes);

    Texture tex{};
    VkImageCreateInfo image_info{.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_SRGB,
        .extent = {width, height, 1}, .mipLevels = 1, .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED};
    VmaAllocationCreateInfo alloc{};
    alloc.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    if (vmaCreateImage(ctx.allocator, &image_info, &alloc,
                       &tex.image, &tex.allocation, nullptr) != VK_SUCCESS) {
        vmaDestroyBuffer(ctx.allocator, staging, staging_allocation);
        return false;
    }

    VkCommandBuffer cmd = beginUpload();
    bool ok = cmd != VK_NULL_HANDLE;
    if (ok) {
        VkImageMemoryBarrier barrier{.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .srcAccessMask = 0, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = tex.image,
            .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {width, height, 1};
        vkCmdCopyBufferToImage(cmd, staging, tex.image,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
        ok = submitUpload(cmd);
    }
    vmaDestroyBuffer(ctx.allocator, staging, staging_allocation);
    if (ok) {
        VkImageViewCreateInfo view{.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = tex.image, .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = VK_FORMAT_R8G8B8A8_SRGB,
            .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        ok = vkCreateImageView(ctx.device, &view, nullptr, &tex.view) == VK_SUCCESS;
    }
    if (!ok) {
        vmaDestroyImage(ctx.allocator, tex.image, tex.allocation);
        return false;
    }
    textures.push_back(tex);
    return true;
}

bool createTextures() {
    auto& ctx = graphics::internal::context;
    constexpr const char* files[] = {
        "bricks.png", "wood.png", "circuit.png", "circuit_specular.png", "circuit_emissive.png"
    };
    for (const char* name : files) {
        const std::string path = std::string("textures/") + name;
        int width = 0, height = 0, channels = 0;
        unsigned char* pixels = stbi_load(path.c_str(), &width, &height, &channels, 4);
        if (!pixels) {
            std::cerr << "Failed to load texture " << path << ": " << stbi_failure_reason() << '\n';
            return false;
        }
        const bool ok = createTexturePixels(pixels, uint32_t(width), uint32_t(height));
        stbi_image_free(pixels);
        if (!ok) return false;
    }
    const unsigned char black[] = {0, 0, 0, 255};
    if (!createTexturePixels(black, 1, 1)) return false;
    VkSamplerCreateInfo sampler{.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT,
        .maxLod = 0.0f};
    return vkCreateSampler(ctx.device, &sampler, nullptr, &texture_sampler) == VK_SUCCESS;
}

bool createShadowMap() {
    auto& ctx = graphics::internal::context;
    // Select a depth format supporting attachment writes and comparison sampling.
    for (VkFormat format : {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D16_UNORM}) {
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(ctx.physical_device, format, &properties);
        constexpr VkFormatFeatureFlags required = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT |
            VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
        if ((properties.optimalTilingFeatures & required) == required) {
            shadow_format = format;
            break;
        }
    }
    if (shadow_format == VK_FORMAT_UNDEFINED) return false;
    VkImageCreateInfo image{.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D, .format = shadow_format,
        .extent = {shadow_size, shadow_size, 1}, .mipLevels = 1, .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE};
    VmaAllocationCreateInfo memory{};
    memory.usage = VMA_MEMORY_USAGE_GPU_ONLY;
    if (vmaCreateImage(ctx.allocator, &image, &memory, &shadow_image, &shadow_allocation, nullptr) != VK_SUCCESS)
        return false;
    VkImageViewCreateInfo view{.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = shadow_image, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = shadow_format,
        .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1}};
    if (vkCreateImageView(ctx.device, &view, nullptr, &shadow_view) != VK_SUCCESS) return false;
    VkSamplerCreateInfo sampler{.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_NEAREST, .minFilter = VK_FILTER_NEAREST,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
        .compareEnable = VK_TRUE, .compareOp = VK_COMPARE_OP_LESS,
        .maxLod = 0.0f, .borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE};
    return vkCreateSampler(ctx.device, &sampler, nullptr, &shadow_sampler) == VK_SUCCESS;
}

bool createDescriptors() {
    auto& ctx = graphics::internal::context;
    VkDescriptorSetLayoutBinding scene_bindings[] = {
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}
    };
    VkDescriptorSetLayoutCreateInfo scene_info{.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 4, .pBindings = scene_bindings};
    if (vkCreateDescriptorSetLayout(ctx.device, &scene_info, nullptr, &scene_layout) != VK_SUCCESS) return false;
    VkDescriptorSetLayoutBinding model_bindings[] = {
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1,
            VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}
    };
    VkDescriptorSetLayoutCreateInfo model_info{.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 4, .pBindings = model_bindings};
    if (vkCreateDescriptorSetLayout(ctx.device, &model_info, nullptr, &model_layout) != VK_SUCCESS) return false;
    VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1},
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 3},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2},
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 10}};
    VkDescriptorPoolCreateInfo pool_info{.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = 4, .poolSizeCount = 4, .pPoolSizes = sizes};
    if (vkCreateDescriptorPool(ctx.device, &pool_info, nullptr, &descriptor_pool) != VK_SUCCESS) return false;
    VkDescriptorSetLayout layouts[] = {scene_layout, model_layout, model_layout, model_layout};
    VkDescriptorSet sets[4]{};
    VkDescriptorSetAllocateInfo allocate{.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = descriptor_pool, .descriptorSetCount = 4, .pSetLayouts = layouts};
    if (vkAllocateDescriptorSets(ctx.device, &allocate, sets) != VK_SUCCESS) return false;
    scene_set = sets[0];
    for (size_t i = 0; i < material_sets.size(); ++i) material_sets[i] = sets[i + 1];

    VkDescriptorBufferInfo scene_buffers[] = {
        {scene_buffer, 0, sizeof(SceneData)},
        {point_buffer, 0, sizeof(PointGpu) * max_lights},
        {spot_buffer, 0, sizeof(SpotGpu) * max_lights}
    };
    VkWriteDescriptorSet scene_writes[3]{};
    for (uint32_t i = 0; i < 3; ++i) {
        scene_writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        scene_writes[i].dstSet = scene_set;
        scene_writes[i].dstBinding = i;
        scene_writes[i].descriptorCount = 1;
        scene_writes[i].descriptorType = i == 0 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER :
            VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        scene_writes[i].pBufferInfo = &scene_buffers[i];
    }
    vkUpdateDescriptorSets(ctx.device, 3, scene_writes, 0, nullptr);
    VkDescriptorImageInfo shadow_info{shadow_sampler, shadow_view, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet shadow_write{.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = scene_set, .dstBinding = 3, .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &shadow_info};
    vkUpdateDescriptorSets(ctx.device, 1, &shadow_write, 0, nullptr);
    VkDescriptorBufferInfo model_info_buffer{model_buffer, 0, sizeof(ModelData)};
    for (uint32_t material = 0; material < 3; ++material) {
        const uint32_t map_indices[] = {material,
            material == 2 ? 3u : 5u,
            material == 2 ? 4u : 5u};
        VkDescriptorImageInfo images[3]{};
        for (uint32_t i = 0; i < 3; ++i) {
            images[i].sampler = texture_sampler;
            images[i].imageView = textures[map_indices[i]].view;
            images[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        }
        VkWriteDescriptorSet writes[4]{};
        for (uint32_t i = 0; i < 4; ++i) {
            writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[i].dstSet = material_sets[material];
            writes[i].dstBinding = i;
            writes[i].descriptorCount = 1;
            writes[i].descriptorType = i == 0 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC :
                VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            if (i == 0) writes[i].pBufferInfo = &model_info_buffer;
            else writes[i].pImageInfo = &images[i - 1];
        }
        vkUpdateDescriptorSets(ctx.device, 4, writes, 0, nullptr);
    }
    return true;
}

bool createPipeline(bool shadow = false) {
    auto& ctx = graphics::internal::context;

    const std::string shader_dir = SHADER_DIR;
    VkShaderModule vert = createShaderModule(
        ctx.device,
        shader_dir + (shadow ? "/shadow.vert.spv" : "/cube.vert.spv")
    );
    VkShaderModule frag = shadow ? VK_NULL_HANDLE : createShaderModule(
        ctx.device,
        shader_dir + "/cube.frag.spv"
    );

    if (vert == VK_NULL_HANDLE || (!shadow && frag == VK_NULL_HANDLE)) {
        if (vert != VK_NULL_HANDLE) {
            vkDestroyShaderModule(ctx.device, vert, nullptr);
        }
        if (frag != VK_NULL_HANDLE) {
            vkDestroyShaderModule(ctx.device, frag, nullptr);
        }
        return false;
    }

    const VkPipelineShaderStageCreateInfo stages[] = {
        {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = VK_SHADER_STAGE_VERTEX_BIT,
            .module = vert,
            .pName = "main",
        },
        {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
            .module = frag,
            .pName = "main",
        },
    };

    const VkVertexInputBindingDescription vertex_binding{
        .binding = 0,
        .stride = sizeof(Vertex),
        .inputRate = VK_VERTEX_INPUT_RATE_VERTEX,
    };

    const VkVertexInputAttributeDescription attributes[] = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, position)},
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, normal)},
        {2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, uv)}
    };
    const VkPipelineVertexInputStateCreateInfo vertex_input{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = 1,
        .pVertexBindingDescriptions = &vertex_binding,
        .vertexAttributeDescriptionCount = shadow ? 1u : 3u,
        .pVertexAttributeDescriptions = attributes,
    };

    const VkPipelineInputAssemblyStateCreateInfo input_assembly{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,  // тип
    };

    const VkPipelineViewportStateCreateInfo viewport_state{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1,
        .scissorCount = 1,
    };

    const VkPipelineRasterizationStateCreateInfo rasterizer{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL,
        .cullMode = VK_CULL_MODE_BACK_BIT,  // задние
        .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE,
        .depthBiasEnable = shadow ? VK_TRUE : VK_FALSE,
        .lineWidth = 1.0f,
    };

    const VkPipelineMultisampleStateCreateInfo multisample{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
    };

    const VkPipelineDepthStencilStateCreateInfo depth_stencil{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
        .depthTestEnable = VK_TRUE,
        .depthWriteEnable = VK_TRUE,  // проверка глубины
        .depthCompareOp = VK_COMPARE_OP_LESS,
    };

    const VkPipelineColorBlendAttachmentState color_blend_attachment{
        .blendEnable = VK_FALSE,
        .colorWriteMask =
            VK_COLOR_COMPONENT_R_BIT |
            VK_COLOR_COMPONENT_G_BIT |
            VK_COLOR_COMPONENT_B_BIT |
            VK_COLOR_COMPONENT_A_BIT,
    };

    const VkPipelineColorBlendStateCreateInfo color_blend{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount = 1,
        .pAttachments = &color_blend_attachment,
    };

    const VkDynamicState dynamic_states[] = {
        VK_DYNAMIC_STATE_VIEWPORT,
        VK_DYNAMIC_STATE_SCISSOR,
        VK_DYNAMIC_STATE_DEPTH_BIAS,
    };

    const VkPipelineDynamicStateCreateInfo dynamic_state{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount = shadow ? 3u : 2u,
        .pDynamicStates = dynamic_states,
    };

    VkDescriptorSetLayout layouts[] = {scene_layout, model_layout};
    VkPushConstantRange effect_range{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4 * sizeof(float)};
    const VkPipelineLayoutCreateInfo layout_info{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 2,
        .pSetLayouts = layouts,
        .pushConstantRangeCount = 1,
        .pPushConstantRanges = &effect_range,
    };

    if (!shadow && vkCreatePipelineLayout(
            ctx.device,
            &layout_info,
            nullptr,
            &pipeline_layout) != VK_SUCCESS) {
        std::cerr << "Failed to create pipeline layout\n";
        vkDestroyShaderModule(ctx.device, vert, nullptr);
        vkDestroyShaderModule(ctx.device, frag, nullptr);
        return false;
    }

    const VkPipelineRenderingCreateInfo rendering{.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
        .depthAttachmentFormat = shadow_format};
    const VkGraphicsPipelineCreateInfo pipeline_info{
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .pNext = shadow ? &rendering : nullptr,
        .stageCount = shadow ? 1u : 2u,
        .pStages = stages,
        .pVertexInputState = &vertex_input,
        .pInputAssemblyState = &input_assembly,
        .pViewportState = &viewport_state,
        .pRasterizationState = &rasterizer,
        .pMultisampleState = &multisample,
        .pDepthStencilState = &depth_stencil,
        .pColorBlendState = shadow ? nullptr : &color_blend,
        .pDynamicState = &dynamic_state,
        .layout = pipeline_layout,
        .renderPass = shadow ? VK_NULL_HANDLE : ctx.render_pass,
        .subpass = 0,
    };

    if (vkCreateGraphicsPipelines(
            ctx.device,
            VK_NULL_HANDLE,
            1,
            &pipeline_info,
            nullptr,
            shadow ? &shadow_pipeline : &pipeline) != VK_SUCCESS) {
        std::cerr << "Failed to create graphics pipeline\n";
        vkDestroyPipelineLayout(ctx.device, pipeline_layout, nullptr);
        pipeline_layout = VK_NULL_HANDLE;
        vkDestroyShaderModule(ctx.device, vert, nullptr);
        vkDestroyShaderModule(ctx.device, frag, nullptr);
        return false;
    }

    vkDestroyShaderModule(ctx.device, vert, nullptr);
    vkDestroyShaderModule(ctx.device, frag, nullptr);

    return true;
}


glm::vec3 currentPosition() { // траектория движения объекта
    glm::vec3 position = object_position;

    if (!trajectory_enabled) {
        return position;
    }

    // Нестандартная 3D-траектория:
    // радиус слегка меняется со временем, а Z движется с другой частотой.
    const float t = animation_time;
    const float angle = 2.0f * pi * trajectory_angular_frequency * t + trajectory_phase;
    const float changing_radius =
        trajectory_radius * (0.75f + 0.25f * std::sin(angle * 0.5f));

    position.x += changing_radius * std::cos(angle);
    position.y += changing_radius * std::sin(angle);
    position.z += trajectory_height *
                  std::sin(2.0f * pi * trajectory_vertical_frequency * t + trajectory_phase);

    return position;
}

glm::mat4 buildModelMatrix() {
    glm::mat4 model(1.0f);

    model = glm::translate(model, currentPosition());

    model = glm::rotate(
        model,
        glm::radians(object_rotation.y),
        glm::vec3(0.0f, 1.0f, 0.0f)
    );

    model = glm::rotate(
        model,
        glm::radians(object_rotation.x),
        glm::vec3(1.0f, 0.0f, 0.0f)
    );

    model = glm::rotate(
        model,
        glm::radians(object_rotation.z),
        glm::vec3(0.0f, 0.0f, 1.0f)
    );

    model = glm::scale(model, object_scale);

    return model;
}

glm::mat4 buildViewMatrix() {
    const float yaw = glm::radians(camera_yaw);
    const float pitch = glm::radians(camera_pitch);

    glm::vec3 forward{
        std::cos(pitch) * std::sin(yaw),
        std::sin(pitch),
        -std::cos(pitch) * std::cos(yaw),
    };

    forward = glm::normalize(forward);

    const glm::vec3 target = camera_position + forward;

    return glm::lookAt(
        camera_position,
        target,
        glm::vec3(0.0f, 1.0f, 0.0f)
    );
}

glm::mat4 buildProjectionMatrix(float aspect) {  // тип проекции 
    glm::mat4 projection;

    if (projection_mode == 0) {
        projection = glm::perspective(
            glm::radians(fov_deg),
            aspect,
            near_plane,
            far_plane
        );
    } else {
        projection = glm::ortho(
            -ortho_size * aspect,
             ortho_size * aspect,
            -ortho_size,
             ortho_size,
            near_plane,
            far_plane
        );
    }

    // Y-flip for Vulkan clip space.
    projection[1][1] *= -1.0f;

    return projection;
}

void resetScene() {
    projection_mode = 0;
    fov_deg = 60.0f;
    ortho_size = 3.0f;
    near_plane = 0.1f;
    far_plane = 100.0f;

    object_position = {0.0f, 0.0f, 0.0f};
    object_rotation = {0.0f, 0.0f, 0.0f};
    object_scale = {1.0f, 1.0f, 1.0f};
    albedo = {1.0f, 1.0f, 1.0f};
    cube_material = 0;
    floor_material = 1;
    effect_enabled = false;
    effect_strength = 0.045f;
    effect_speed = 2.0f;
    specular_color = {1.0f, 1.0f, 1.0f};
    shininess = 32.0f;
    ambient_color = {0.13f, 0.13f, 0.17f};
    directional_direction = {-0.5f, -1.0f, -0.5f};
    directional_color = {1.0f, 1.0f, 1.0f};
    directional_intensity = 1.2f;
    point_lights = {PointLight{}};
    spot_lights = {SpotLight{}};

    animation_playing = true;
    animation_speed = 1.0f;
    animation_time = 0.0f;

    trajectory_enabled = true;
    trajectory_radius = 1.25f;
    trajectory_height = 1.25f;
    trajectory_angular_frequency = 1.0f;
    trajectory_vertical_frequency = 1.5f;
    trajectory_phase = 0.0f;

    auto_rotate = true;
    rotation_speed = {20.0f, 45.0f, 25.0f};

    camera_position = {7.0f, 5.0f, 10.0f};
    camera_yaw = -35.0f;
    camera_pitch = -26.0f;
    shadows_enabled = true;
    shadow_extent = 10.0f;
    shadow_bias = 1.25f;
    shadow_slope_bias = 1.75f;
}

} // namespace

void destroyResources() {
    auto& ctx = graphics::internal::context;
    if (shadow_pipeline) vkDestroyPipeline(ctx.device, shadow_pipeline, nullptr);
    if (pipeline) vkDestroyPipeline(ctx.device, pipeline, nullptr);
    if (pipeline_layout) vkDestroyPipelineLayout(ctx.device, pipeline_layout, nullptr);
    if (descriptor_pool) vkDestroyDescriptorPool(ctx.device, descriptor_pool, nullptr);
    if (shadow_sampler) vkDestroySampler(ctx.device, shadow_sampler, nullptr);
    if (shadow_view) vkDestroyImageView(ctx.device, shadow_view, nullptr);
    if (shadow_image) vmaDestroyImage(ctx.allocator, shadow_image, shadow_allocation);
    if (texture_sampler) vkDestroySampler(ctx.device, texture_sampler, nullptr);
    for (const Texture& tex : textures) {
        if (tex.view) vkDestroyImageView(ctx.device, tex.view, nullptr);
        if (tex.image) vmaDestroyImage(ctx.allocator, tex.image, tex.allocation);
    }
    textures.clear();
    if (model_layout) vkDestroyDescriptorSetLayout(ctx.device, model_layout, nullptr);
    if (scene_layout) vkDestroyDescriptorSetLayout(ctx.device, scene_layout, nullptr);
    if (spot_buffer) vmaDestroyBuffer(ctx.allocator, spot_buffer, spot_allocation);
    if (point_buffer) vmaDestroyBuffer(ctx.allocator, point_buffer, point_allocation);
    if (model_buffer) vmaDestroyBuffer(ctx.allocator, model_buffer, model_allocation);
    if (scene_buffer) vmaDestroyBuffer(ctx.allocator, scene_buffer, scene_allocation);
    if (index_buffer) vmaDestroyBuffer(ctx.allocator, index_buffer, index_buffer_allocation);
    if (vertex_buffer) vmaDestroyBuffer(ctx.allocator, vertex_buffer, vertex_buffer_allocation);
    if (upload_pool) vkDestroyCommandPool(ctx.device, upload_pool, nullptr);
}
bool initialize() {
    generateCube();
    auto& ctx = graphics::internal::context;
    VkCommandPoolCreateInfo pool{.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .queueFamilyIndex = ctx.graphics_queue_index};
    if (vkCreateCommandPool(ctx.device, &pool, nullptr, &upload_pool) != VK_SUCCESS) return false;
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(ctx.physical_device, &properties);
    const VkDeviceSize alignment = properties.limits.minUniformBufferOffsetAlignment;
    model_stride = (sizeof(ModelData) + alignment - 1) & ~(alignment - 1);
    const bool ok = createBufferWithData(
            cube_vertices.size() * sizeof(Vertex),
            VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
            cube_vertices.data(),
            vertex_buffer,
            vertex_buffer_allocation) &&
        createBufferWithData(
            cube_indices.size() * sizeof(uint16_t),
            VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
            cube_indices.data(),
            index_buffer,
            index_buffer_allocation) &&
        createWritableBuffer(sizeof(SceneData), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, scene_buffer, scene_allocation) &&
        createWritableBuffer(model_stride * 2, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, model_buffer, model_allocation) &&
        createWritableBuffer(sizeof(PointGpu) * max_lights, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, point_buffer, point_allocation) &&
        createWritableBuffer(sizeof(SpotGpu) * max_lights, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, spot_buffer, spot_allocation) &&
        createTextures() && createShadowMap() && createDescriptors() && createPipeline() && createPipeline(true);
    if (!ok) {
        std::cerr << "Failed to create texturing resources\n";
        destroyResources();
        return false;
    }
    return true;
}

void shutdown() {
    auto& ctx = graphics::internal::context;
    vkQueueWaitIdle(ctx.graphics_queue);
    destroyResources();
}

void update(double time) {
    static double previous_time = time;
    float delta_time = static_cast<float>(time - previous_time);
    previous_time = time;

    // Защита от большого скачка времени после перетягивания окна/отладки.
    delta_time = glm::clamp(delta_time, 0.0f, 0.1f);

    if (animation_playing) {
        const float dt = delta_time * animation_speed;
        animation_time += dt;

        if (auto_rotate) {
            object_rotation += rotation_speed * dt;
        }
    }

    ImGui::SetNextWindowSizeConstraints(ImVec2(340.0f, 300.0f), ImVec2(1000.0f, 1200.0f));
    ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(350, 650), ImGuiCond_FirstUseEver);
    ImGui::Begin("CG Lab 4 - Shadow mapping");

    ImGui::Text("Variant 1: Cube");
    ImGui::Separator();
    if (ImGui::CollapsingHeader("Shadows (sun)", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Checkbox("Shadows enabled", &shadows_enabled);
        ImGui::SliderFloat("Ortho half extent", &shadow_extent, 2.0f, 20.0f);
        ImGui::Text("Coverage: %.1f x %.1f", shadow_extent * 2, shadow_extent * 2);
        ImGui::SliderFloat("Depth bias", &shadow_bias, 0.0f, 8.0f);
        ImGui::SliderFloat("Slope bias", &shadow_slope_bias, 0.0f, 8.0f);
        ImGui::Text("Shadow map: %u x %u", shadow_size, shadow_size);
    }

    if (ImGui::CollapsingHeader("Projection", ImGuiTreeNodeFlags_DefaultOpen)) {
        const char* projection_items[] = {
            "Perspective",
            "Orthographic"
        };

        ImGui::Combo(
            "Type",
            &projection_mode,
            projection_items,
            2
        );

        if (projection_mode == 0) {
            ImGui::SliderFloat(
                "FOV",
                &fov_deg,
                20.0f,
                120.0f,
                "%.1f deg"
            );
        } else {
            ImGui::SliderFloat(
                "Ortho size",
                &ortho_size,
                0.5f,
                15.0f
            );
        }

        ImGui::SliderFloat(
            "Near",
            &near_plane,
            0.01f,
            5.0f
        );

        ImGui::SliderFloat(
            "Far",
            &far_plane,
            10.0f,
            200.0f
        );
    }

    if (ImGui::CollapsingHeader("Transform", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::DragFloat3(
            "Position",
            &object_position.x,
            0.01f
        );

        ImGui::DragFloat3( // измеяет позицию
            "Rotation (deg)",
            &object_rotation.x,
            1.0f,
            -360.0f,
            360.0f
        );

        ImGui::DragFloat3(
            "Scale",
            &object_scale.x,
            0.01f,
            0.05f,
            10.0f
        );
    }

    if (ImGui::CollapsingHeader("Material", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Combo("Cube texture", &cube_material, material_names, 3);
        ImGui::Combo("Floor texture", &floor_material, material_names, 3);
        ImGui::ColorEdit3("Albedo tint", &albedo.x);
        ImGui::ColorEdit3("Specular color", &specular_color.x);
        ImGui::SliderFloat("Shininess", &shininess, 2.0f, 128.0f);
        ImGui::Checkbox("Animated sampling (cube)", &effect_enabled);
        if (effect_enabled) {
            ImGui::SliderFloat("Distortion", &effect_strength, 0.0f, 0.15f);
            ImGui::SliderFloat("Effect speed", &effect_speed, 0.0f, 8.0f);
        }
    }

    if (ImGui::CollapsingHeader("Animation", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::Button(animation_playing ? "Pause" : "Play")) {
            animation_playing = !animation_playing;
        }

        ImGui::SameLine();

        if (ImGui::Button("Reset time")) {
            animation_time = 0.0f;
        }

        ImGui::Text("Time: %.2f s", animation_time);

        ImGui::SliderFloat(
            "Speed",
            &animation_speed,
            0.0f,
            3.0f,
            "%.2fx"
        );

        ImGui::Separator();

        ImGui::Checkbox( // вкл/выкл
            "Trajectory",
            &trajectory_enabled
        );

        ImGui::SliderFloat(
            "Radius",
            &trajectory_radius,
            0.0f,
            4.0f
        );

        ImGui::SliderFloat(
            "Height",
            &trajectory_height,
            0.0f,
            4.0f
        );

        ImGui::SliderFloat(
            "Angular freq",
            &trajectory_angular_frequency,
            0.1f,
            3.0f
        );

        ImGui::SliderFloat(
            "Vertical freq",
            &trajectory_vertical_frequency,
            0.1f,
            4.0f
        );

        ImGui::SliderFloat(
            "Phase",
            &trajectory_phase,
            -pi,
            pi
        );

        ImGui::Separator();

        ImGui::Checkbox(
            "Auto rotation",
            &auto_rotate
        );

        ImGui::SliderFloat3(
            "Rotation speed",
            &rotation_speed.x,
            -180.0f,
            180.0f,
            "%.1f deg/s"
        );
    }

    if (ImGui::CollapsingHeader("Camera", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::DragFloat3(
            "Camera position",
            &camera_position.x,
            0.05f
        );

        ImGui::SliderFloat(
            "Yaw",
            &camera_yaw,
            -180.0f,
            180.0f
        );

        ImGui::SliderFloat(
            "Pitch",
            &camera_pitch,
            -89.0f,
            89.0f
        );
    }

    if (ImGui::CollapsingHeader("Lighting", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::ColorEdit3("Ambient", &ambient_color.x);
        ImGui::DragFloat3("Sun direction", &directional_direction.x, 0.02f, -1.0f, 1.0f);
        ImGui::ColorEdit3("Sun color", &directional_color.x);
        ImGui::SliderFloat("Sun intensity", &directional_intensity, 0.0f, 5.0f);
    }
    if (ImGui::CollapsingHeader("Point lights", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (point_lights.size() < max_lights && ImGui::Button("Add point light"))
            point_lights.emplace_back();
        for (size_t i = 0; i < point_lights.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            ImGui::Separator();
            ImGui::Text("Point %d", static_cast<int>(i + 1));
            ImGui::SameLine();
            if (ImGui::Button("Remove")) {
                point_lights.erase(point_lights.begin() + i);
                ImGui::PopID();
                --i;
                continue;
            }
            auto& light = point_lights[i];
            ImGui::DragFloat3("Position", &light.position.x, 0.05f);
            ImGui::ColorEdit3("Color", &light.color.x);
            ImGui::SliderFloat("Intensity", &light.intensity, 0.0f, 30.0f);
            ImGui::PopID();
        }
    }
    if (ImGui::CollapsingHeader("Spot lights", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (spot_lights.size() < max_lights && ImGui::Button("Add spot light"))
            spot_lights.emplace_back();
        for (size_t i = 0; i < spot_lights.size(); ++i) {
            ImGui::PushID(100 + static_cast<int>(i));
            ImGui::Separator();
            ImGui::Text("Spot %d", static_cast<int>(i + 1));
            ImGui::SameLine();
            if (ImGui::Button("Remove")) {
                spot_lights.erase(spot_lights.begin() + i);
                ImGui::PopID();
                --i;
                continue;
            }
            auto& light = spot_lights[i];
            ImGui::DragFloat3("Position", &light.position.x, 0.05f);
            ImGui::DragFloat3("Direction", &light.direction.x, 0.02f, -1.0f, 1.0f);
            ImGui::ColorEdit3("Color", &light.color.x);
            ImGui::SliderFloat("Intensity", &light.intensity, 0.0f, 50.0f);
            ImGui::SliderFloat("Inner angle", &light.inner_angle, 1.0f, 80.0f);
            ImGui::SliderFloat("Outer angle", &light.outer_angle, light.inner_angle, 89.0f);
            light.outer_angle = glm::max(light.outer_angle, light.inner_angle);
            ImGui::PopID();
        }
    }

    if (ImGui::Button("Reset all")) {
        resetScene();
    }

    ImGui::End();
}

void render(const graphics::internal::FrameData& fd) {  // отрисовка кадра
    auto& ctx = graphics::internal::context;
    const VkCommandBuffer cmd = fd.command_buffer;

    vkResetCommandBuffer(cmd, 0);

    const VkCommandBufferBeginInfo begin_info{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };

    vkBeginCommandBuffer(cmd, &begin_info);

    const float aspect =
        static_cast<float>(ctx.swapchain_extent.width) /
        static_cast<float>(ctx.swapchain_extent.height);

    const glm::vec3 sun_direction = glm::length(directional_direction) > 0.001f
        ? glm::normalize(directional_direction) : glm::vec3(0, -1, 0);
    const glm::vec3 light_target(0, -1, 0);
    const glm::vec3 light_up = std::abs(sun_direction.y) > 0.99f
        ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
    glm::mat4 light_projection = glm::ortho(-shadow_extent, shadow_extent,
        -shadow_extent, shadow_extent, 0.1f, 40.0f);
    light_projection[1][1] *= -1.0f;
    const glm::mat4 light_vp = light_projection *
        glm::lookAt(light_target - sun_direction * 20.0f, light_target, light_up);
    const SceneData scene{
        buildProjectionMatrix(aspect) * buildViewMatrix(),
        glm::vec4(camera_position, 1.0f),
        glm::vec4(ambient_color, 1.0f),
        glm::vec4(glm::length(directional_direction) > 0.001f
            ? glm::normalize(directional_direction) : glm::vec3(0.0f, -1.0f, 0.0f), 0.0f),
        glm::vec4(directional_color, directional_intensity),
        glm::ivec4(static_cast<int>(point_lights.size()), static_cast<int>(spot_lights.size()), 0, 0),
        light_vp, glm::vec4(shadows_enabled ? 1.0f : 0.0f, 0, 0, 0)
    };
    const glm::mat4 model_matrix = buildModelMatrix();
    const ModelData model{
        model_matrix,
        glm::transpose(glm::inverse(model_matrix)),
        glm::vec4(albedo, shininess),
        glm::vec4(specular_color, 1.0f)
    };
    writeBuffer(scene_allocation, &scene, sizeof(scene));
    writeBuffer(model_allocation, &model, sizeof(model), 0);
    const glm::mat4 floor_matrix = glm::scale(
        glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -3.3f, 0.0f)),
        glm::vec3(6.0f, 0.08f, 6.0f));
    const ModelData floor_model{floor_matrix,
        glm::transpose(glm::inverse(floor_matrix)),
        glm::vec4(1.0f, 1.0f, 1.0f, 32.0f),
        glm::vec4(1.0f)};
    writeBuffer(model_allocation, &floor_model, sizeof(floor_model), model_stride);
    std::vector<PointGpu> point_data;
    for (const auto& light : point_lights)
        point_data.push_back({glm::vec4(light.position, 1.0f),
            glm::vec4(light.color, light.intensity)});
    if (!point_data.empty())
        writeBuffer(point_allocation, point_data.data(), point_data.size() * sizeof(PointGpu));

    std::vector<SpotGpu> spot_data;
    for (const auto& light : spot_lights) {
        const glm::vec3 direction = glm::length(light.direction) > 0.001f
            ? glm::normalize(light.direction) : glm::vec3(0.0f, -1.0f, 0.0f);
        spot_data.push_back({glm::vec4(light.position, 1.0f),
            glm::vec4(direction, std::cos(glm::radians(light.inner_angle))),
            glm::vec4(light.color, light.intensity),
            glm::vec4(std::cos(glm::radians(light.outer_angle)), 0.0f, 0.0f, 0.0f)});
    }
    if (!spot_data.empty())
        writeBuffer(spot_allocation, spot_data.data(), spot_data.size() * sizeof(SpotGpu));

    // Every frame: depth-only dynamic rendering from the sun, then the main pass.
    VkImageMemoryBarrier to_depth{.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = shadow_initialized ? VkAccessFlags(VK_ACCESS_SHADER_READ_BIT) : VkAccessFlags(0),
        .dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
        .oldLayout = shadow_initialized ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = shadow_image, .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1}};
    vkCmdPipelineBarrier(cmd, shadow_initialized ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
        0, 0, nullptr, 0, nullptr, 1, &to_depth);
    const VkRenderingAttachmentInfo depth_attachment{.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = shadow_view, .imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .clearValue = {.depthStencil = {1.0f, 0}}};
    const VkRenderingInfo shadow_rendering{.sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
        .renderArea = {{0, 0}, {shadow_size, shadow_size}}, .layerCount = 1,
        .pDepthAttachment = &depth_attachment};
    vkCmdBeginRendering(cmd, &shadow_rendering);
    const VkViewport shadow_viewport{0, 0, float(shadow_size), float(shadow_size), 0, 1};
    const VkRect2D shadow_scissor{{0, 0}, {shadow_size, shadow_size}};
    vkCmdSetViewport(cmd, 0, 1, &shadow_viewport);
    vkCmdSetScissor(cmd, 0, 1, &shadow_scissor);
    vkCmdSetDepthBias(cmd, shadow_bias, 0.0f, shadow_slope_bias);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, shadow_pipeline);
    const VkDeviceSize shadow_vertex_offset = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &vertex_buffer, &shadow_vertex_offset);
    vkCmdBindIndexBuffer(cmd, index_buffer, 0, VK_INDEX_TYPE_UINT16);
    for (uint32_t object = 0; object < 2; ++object) {
        const uint32_t offset = static_cast<uint32_t>(object * model_stride);
        const VkDescriptorSet depth_sets[] = {scene_set, material_sets[object == 0 ? cube_material : floor_material]};
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout, 0, 2, depth_sets, 1, &offset);
        vkCmdDrawIndexed(cmd, static_cast<uint32_t>(cube_indices.size()), 1, 0, 0, 0);
    }
    vkCmdEndRendering(cmd);
    VkImageMemoryBarrier to_sample = to_depth;
    to_sample.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    to_sample.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    to_sample.oldLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    to_sample.newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &to_sample);
    shadow_initialized = true;

    const VkClearValue clear_values[] = {
        {
            .color = {{0.035f, 0.045f, 0.065f, 1.0f}}
        },
        {
            .depthStencil = {1.0f, 0}
        },
    };

    const VkRenderPassBeginInfo render_pass_begin{
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
        .renderPass = ctx.render_pass,
        .framebuffer = fd.framebuffer,
        .renderArea = {
            .offset = {0, 0},
            .extent = ctx.swapchain_extent,
        },
        .clearValueCount = 2,
        .pClearValues = clear_values,
    };

    vkCmdBeginRenderPass(
        cmd,
        &render_pass_begin,
        VK_SUBPASS_CONTENTS_INLINE
    );

    const VkViewport viewport{
        .x = 0.0f,
        .y = 0.0f,
        .width = static_cast<float>(ctx.swapchain_extent.width),
        .height = static_cast<float>(ctx.swapchain_extent.height),
        .minDepth = 0.0f,
        .maxDepth = 1.0f,
    };

    const VkRect2D scissor{
        .offset = {0, 0},
        .extent = ctx.swapchain_extent,
    };

    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &scissor);

    vkCmdBindPipeline(  // подключаем конвейер
        cmd,
        VK_PIPELINE_BIND_POINT_GRAPHICS,
        pipeline
    );

    const VkDeviceSize vertex_offset = 0;

    vkCmdBindVertexBuffers(  
        cmd,
        0,
        1,
        &vertex_buffer,
        &vertex_offset
    );

    vkCmdBindIndexBuffer(
        cmd,
        index_buffer,
        0,
        VK_INDEX_TYPE_UINT16
    );

    const VkDescriptorSet sets[] = {scene_set, material_sets[cube_material]};
    const uint32_t cube_offset = 0;
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
        pipeline_layout, 0, 2, sets, 1, &cube_offset);
    const EffectData cube_effect{effect_enabled ? 1 : 0,
        animation_time, effect_strength, effect_speed};
    vkCmdPushConstants(cmd, pipeline_layout, VK_SHADER_STAGE_FRAGMENT_BIT,
        0, sizeof(cube_effect), &cube_effect);

    vkCmdDrawIndexed(  // рисуем куб
        cmd,
        static_cast<uint32_t>(cube_indices.size()),
        1,
        0,
        0,
        0
    );

    const VkDescriptorSet floor_sets[] = {scene_set, material_sets[floor_material]};
    const uint32_t floor_offset = static_cast<uint32_t>(model_stride);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
        pipeline_layout, 0, 2, floor_sets, 1, &floor_offset);
    const EffectData floor_effect{};
    vkCmdPushConstants(cmd, pipeline_layout, VK_SHADER_STAGE_FRAGMENT_BIT,
        0, sizeof(floor_effect), &floor_effect);
    vkCmdDrawIndexed(cmd, static_cast<uint32_t>(cube_indices.size()), 1, 0, 0, 0);

    vkCmdEndRenderPass(cmd);
    vkEndCommandBuffer(cmd);
}

} // namespace application
