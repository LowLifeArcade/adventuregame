#include "renderer_vk.h"

#include <SDL_vulkan.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

typedef struct {
    float x, y, u, v, r, g, b, a;
} Vertex;

struct Renderer {
    SDL_Window *window;
    VkInstance instance;
    VkSurfaceKHR surface;
    VkPhysicalDevice physical;
    VkDevice device;
    uint32_t queue_family;
    VkQueue queue;
    VkSwapchainKHR swapchain;
    VkFormat format;
    VkExtent2D extent;
    uint32_t image_count;
    VkImage *images;
    VkImageView *views;
    VkFramebuffer *framebuffers;
    VkRenderPass render_pass;
    VkDescriptorSetLayout descriptor_layout;
    VkPipelineLayout pipeline_layout;
    VkPipeline pipeline;
    VkCommandPool command_pool;
    VkCommandBuffer command;
    VkSemaphore acquired;
    VkSemaphore complete;
    VkFence fence;
    VkBuffer vertex_buffer;
    VkDeviceMemory vertex_memory;
    VkDeviceSize vertex_capacity;
    VkImage atlas;
    VkDeviceMemory atlas_memory;
    VkImageView atlas_view;
    VkSampler sampler;
    VkDescriptorPool descriptor_pool;
    VkDescriptorSet descriptor_set;
};

#define VK_TRY(call) do { VkResult result_ = (call); if (result_ != VK_SUCCESS) { \
    fprintf(stderr, "Vulkan error %d at %s:%d\n", result_, __FILE__, __LINE__); goto fail; } } while (0)

static uint32_t memory_type(Renderer *r, uint32_t bits, VkMemoryPropertyFlags flags) {
    VkPhysicalDeviceMemoryProperties props;
    vkGetPhysicalDeviceMemoryProperties(r->physical, &props);
    for (uint32_t i = 0; i < props.memoryTypeCount; ++i) {
        if ((bits & (1u << i)) && (props.memoryTypes[i].propertyFlags & flags) == flags) return i;
    }
    return UINT32_MAX;
}

static bool create_buffer(Renderer *r, VkDeviceSize size, VkBufferUsageFlags usage,
                          VkMemoryPropertyFlags properties, VkBuffer *buffer, VkDeviceMemory *memory) {
    VkBufferCreateInfo info = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = size,
                               .usage = usage, .sharingMode = VK_SHARING_MODE_EXCLUSIVE};
    if (vkCreateBuffer(r->device, &info, NULL, buffer) != VK_SUCCESS) return false;
    VkMemoryRequirements requirements;
    vkGetBufferMemoryRequirements(r->device, *buffer, &requirements);
    VkMemoryAllocateInfo allocation = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = requirements.size,
        .memoryTypeIndex = memory_type(r, requirements.memoryTypeBits, properties)};
    if (allocation.memoryTypeIndex == UINT32_MAX || vkAllocateMemory(r->device, &allocation, NULL, memory) != VK_SUCCESS) return false;
    return vkBindBufferMemory(r->device, *buffer, *memory, 0) == VK_SUCCESS;
}

static unsigned char *read_file(const char *path, size_t *size) {
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    fseek(file, 0, SEEK_END);
    long length = ftell(file);
    rewind(file);
    unsigned char *data = malloc((size_t)length);
    if (!data || fread(data, 1, (size_t)length, file) != (size_t)length) {
        free(data); fclose(file); return NULL;
    }
    fclose(file);
    *size = (size_t)length;
    return data;
}

static VkShaderModule shader(Renderer *r, const char *name) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s.spv", SHADER_PATH, name);
    size_t size = 0;
    unsigned char *bytes = read_file(path, &size);
    if (!bytes) { fprintf(stderr, "Could not read shader: %s\n", path); return VK_NULL_HANDLE; }
    VkShaderModuleCreateInfo info = {.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
                                     .codeSize = size, .pCode = (const uint32_t *)bytes};
    VkShaderModule module = VK_NULL_HANDLE;
    vkCreateShaderModule(r->device, &info, NULL, &module);
    free(bytes);
    return module;
}

static bool create_swapchain(Renderer *r) {
    VkSurfaceCapabilitiesKHR caps;
    VK_TRY(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(r->physical, r->surface, &caps));
    uint32_t format_count = 0;
    VK_TRY(vkGetPhysicalDeviceSurfaceFormatsKHR(r->physical, r->surface, &format_count, NULL));
    VkSurfaceFormatKHR *formats = calloc(format_count, sizeof(*formats));
    VK_TRY(vkGetPhysicalDeviceSurfaceFormatsKHR(r->physical, r->surface, &format_count, formats));
    VkSurfaceFormatKHR chosen = formats[0];
    for (uint32_t i = 0; i < format_count; ++i) {
        if (formats[i].format == VK_FORMAT_B8G8R8A8_SRGB) chosen = formats[i];
    }
    free(formats);

    uint32_t present_mode_count = 0;
    VK_TRY(vkGetPhysicalDeviceSurfacePresentModesKHR(r->physical, r->surface, &present_mode_count, NULL));
    VkPresentModeKHR *present_modes = calloc(present_mode_count, sizeof(*present_modes));
    VK_TRY(vkGetPhysicalDeviceSurfacePresentModesKHR(r->physical, r->surface, &present_mode_count, present_modes));
    VkPresentModeKHR present_mode = VK_PRESENT_MODE_FIFO_KHR;
    for (uint32_t i = 0; i < present_mode_count; ++i) {
        if (present_modes[i] == VK_PRESENT_MODE_MAILBOX_KHR) {
            present_mode = VK_PRESENT_MODE_MAILBOX_KHR;
            break;
        }
    }
    free(present_modes);

    int width, height;
    SDL_Vulkan_GetDrawableSize(r->window, &width, &height);
    r->extent = caps.currentExtent.width != UINT32_MAX ? caps.currentExtent : (VkExtent2D){(uint32_t)width, (uint32_t)height};
    r->format = chosen.format;
    uint32_t count = caps.minImageCount + 1;
    if (caps.maxImageCount && count > caps.maxImageCount) count = caps.maxImageCount;
    VkSwapchainCreateInfoKHR info = {.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = r->surface, .minImageCount = count, .imageFormat = chosen.format,
        .imageColorSpace = chosen.colorSpace, .imageExtent = r->extent, .imageArrayLayers = 1,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .preTransform = caps.currentTransform, .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        .presentMode = present_mode, .clipped = VK_TRUE, .oldSwapchain = VK_NULL_HANDLE};
    VK_TRY(vkCreateSwapchainKHR(r->device, &info, NULL, &r->swapchain));
    VK_TRY(vkGetSwapchainImagesKHR(r->device, r->swapchain, &r->image_count, NULL));
    r->images = calloc(r->image_count, sizeof(*r->images));
    r->views = calloc(r->image_count, sizeof(*r->views));
    r->framebuffers = calloc(r->image_count, sizeof(*r->framebuffers));
    VK_TRY(vkGetSwapchainImagesKHR(r->device, r->swapchain, &r->image_count, r->images));
    for (uint32_t i = 0; i < r->image_count; ++i) {
        VkImageViewCreateInfo view = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = r->images[i], .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = r->format,
            .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        VK_TRY(vkCreateImageView(r->device, &view, NULL, &r->views[i]));
    }
    return true;
fail:
    return false;
}

static bool create_pipeline(Renderer *r) {
    VkAttachmentDescription attachment = {.format = r->format, .samples = VK_SAMPLE_COUNT_1_BIT,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED, .finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR};
    VkAttachmentReference reference = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass = {.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
                                    .colorAttachmentCount = 1, .pColorAttachments = &reference};
    VkSubpassDependency dependency = {.srcSubpass = VK_SUBPASS_EXTERNAL, .dstSubpass = 0,
        .srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        .dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT};
    VkRenderPassCreateInfo pass = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
        .attachmentCount = 1, .pAttachments = &attachment, .subpassCount = 1, .pSubpasses = &subpass,
        .dependencyCount = 1, .pDependencies = &dependency};
    VK_TRY(vkCreateRenderPass(r->device, &pass, NULL, &r->render_pass));

    VkShaderModule vert = shader(r, "sprite.vert");
    VkShaderModule frag = shader(r, "sprite.frag");
    if (!vert || !frag) goto fail;
    VkPipelineShaderStageCreateInfo stages[2] = {
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vert, .pName = "main"},
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = frag, .pName = "main"}};
    VkVertexInputBindingDescription binding = {0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription attrs[3] = {
        {0, 0, VK_FORMAT_R32G32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32_SFLOAT, 2 * sizeof(float)},
        {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 4 * sizeof(float)}};
    VkPipelineVertexInputStateCreateInfo vertices = {.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = 1, .pVertexBindingDescriptions = &binding,
        .vertexAttributeDescriptionCount = 3, .pVertexAttributeDescriptions = attrs};
    VkPipelineInputAssemblyStateCreateInfo assembly = {.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
                                                       .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    VkPipelineViewportStateCreateInfo viewport = {.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
                                                   .viewportCount = 1, .scissorCount = 1};
    VkPipelineRasterizationStateCreateInfo raster = {.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .frontFace = VK_FRONT_FACE_CLOCKWISE, .lineWidth = 1};
    VkPipelineMultisampleStateCreateInfo samples = {.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
                                                     .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT};
    VkPipelineColorBlendAttachmentState blend_attachment = {.blendEnable = VK_TRUE,
        .srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA, .dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        .colorBlendOp = VK_BLEND_OP_ADD, .srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE,
        .dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, .alphaBlendOp = VK_BLEND_OP_ADD,
        .colorWriteMask = 0xf};
    VkPipelineColorBlendStateCreateInfo blend = {.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
                                                  .attachmentCount = 1, .pAttachments = &blend_attachment};
    VkDynamicState dynamic_states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic = {.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
                                                 .dynamicStateCount = 2, .pDynamicStates = dynamic_states};
    VkPushConstantRange push = {VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(float) * 2};
    VkPipelineLayoutCreateInfo layout = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1, .pSetLayouts = &r->descriptor_layout, .pushConstantRangeCount = 1, .pPushConstantRanges = &push};
    VK_TRY(vkCreatePipelineLayout(r->device, &layout, NULL, &r->pipeline_layout));
    VkGraphicsPipelineCreateInfo pipeline = {.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .stageCount = 2, .pStages = stages, .pVertexInputState = &vertices, .pInputAssemblyState = &assembly,
        .pViewportState = &viewport, .pRasterizationState = &raster, .pMultisampleState = &samples,
        .pColorBlendState = &blend, .pDynamicState = &dynamic, .layout = r->pipeline_layout,
        .renderPass = r->render_pass, .subpass = 0};
    VK_TRY(vkCreateGraphicsPipelines(r->device, VK_NULL_HANDLE, 1, &pipeline, NULL, &r->pipeline));
    vkDestroyShaderModule(r->device, vert, NULL);
    vkDestroyShaderModule(r->device, frag, NULL);
    for (uint32_t i = 0; i < r->image_count; ++i) {
        VkFramebufferCreateInfo fb = {.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
            .renderPass = r->render_pass, .attachmentCount = 1, .pAttachments = &r->views[i],
            .width = r->extent.width, .height = r->extent.height, .layers = 1};
        VK_TRY(vkCreateFramebuffer(r->device, &fb, NULL, &r->framebuffers[i]));
    }
    return true;
fail:
    return false;
}

static void destroy_swapchain(Renderer *r) {
    if (!r->device) return;
    for (uint32_t i = 0; i < r->image_count; ++i) {
        if (r->framebuffers && r->framebuffers[i]) vkDestroyFramebuffer(r->device, r->framebuffers[i], NULL);
        if (r->views && r->views[i]) vkDestroyImageView(r->device, r->views[i], NULL);
    }
    free(r->framebuffers); free(r->views); free(r->images);
    r->framebuffers = NULL; r->views = NULL; r->images = NULL; r->image_count = 0;
    if (r->pipeline) vkDestroyPipeline(r->device, r->pipeline, NULL);
    if (r->pipeline_layout) vkDestroyPipelineLayout(r->device, r->pipeline_layout, NULL);
    if (r->render_pass) vkDestroyRenderPass(r->device, r->render_pass, NULL);
    if (r->swapchain) vkDestroySwapchainKHR(r->device, r->swapchain, NULL);
    r->pipeline = VK_NULL_HANDLE; r->pipeline_layout = VK_NULL_HANDLE;
    r->render_pass = VK_NULL_HANDLE; r->swapchain = VK_NULL_HANDLE;
}

static bool rebuild_swapchain(Renderer *r) {
    vkDeviceWaitIdle(r->device);
    destroy_swapchain(r);
    return create_swapchain(r) && create_pipeline(r);
}

static bool immediate_submit(Renderer *r, void (*record)(Renderer *, VkCommandBuffer, void *), void *data) {
    VkCommandBufferAllocateInfo allocation = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = r->command_pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1};
    VkCommandBuffer command;
    if (vkAllocateCommandBuffers(r->device, &allocation, &command) != VK_SUCCESS) return false;
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                      .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    vkBeginCommandBuffer(command, &begin);
    record(r, command, data);
    vkEndCommandBuffer(command);
    VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &command};
    vkQueueSubmit(r->queue, 1, &submit, VK_NULL_HANDLE);
    vkQueueWaitIdle(r->queue);
    vkFreeCommandBuffers(r->device, r->command_pool, 1, &command);
    return true;
}

typedef struct { VkBuffer staging; } Upload;
static void record_upload(Renderer *r, VkCommandBuffer cmd, void *opaque) {
    Upload *upload = opaque;
    VkImageMemoryBarrier to_transfer = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = 0, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = r->atlas, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         0, 0, NULL, 0, NULL, 1, &to_transfer);
    VkBufferImageCopy copy = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {32, 16, 1}};
    vkCmdCopyBufferToImage(cmd, upload->staging, r->atlas, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    VkImageMemoryBarrier to_shader = to_transfer;
    to_shader.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    to_shader.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    to_shader.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    to_shader.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         0, 0, NULL, 0, NULL, 1, &to_shader);
}

static bool create_atlas(Renderer *r) {
    uint32_t pixels[32 * 16] = {0};
    for (int y = 0; y < 4; ++y) for (int x = 0; x < 32; ++x) pixels[y * 32 + x] = 0xffffffffu;
    /* Four deliberately chunky 8x12 walk frames. Palette is packed ABGR. */
    static const char *frames[4][12] = {
        {"..HH....", ".HHHH...", ".HFFH...", ".HFFH...", "..CC....", ".CCCC...", ".CCCC...", "..CC....", "..CC....", ".L..L...", ".L..L...", "LL..LL.."},
        {"..HH....", ".HHHH...", ".HFFH...", ".HFFH...", "..CC....", ".CCCC...", ".CCCC...", "..CC....", ".CCC....", ".L.L....", "L..L....", "...LL..."},
        {"..HH....", ".HHHH...", ".HFFH...", ".HFFH...", "..CC....", ".CCCC...", ".CCCC...", "..CC....", "..CC....", "..LL....", "..LL....", ".L..L..."},
        {"..HH....", ".HHHH...", ".HFFH...", ".HFFH...", "..CC....", ".CCCC...", ".CCCC...", "..CC....", ".CCC....", ".L.L....", ".L..L...", "LL......"}};
    for (int f = 0; f < 4; ++f) for (int y = 0; y < 12; ++y) for (int x = 0; x < 8; ++x) {
        char p = frames[f][y][x];
        uint32_t color = p == 'H' ? 0xff2f4f78u : p == 'F' ? 0xff8fccebu :
                         p == 'C' ? 0xffde9448u : p == 'L' ? 0xff293548u : 0;
        pixels[(y + 4) * 32 + f * 8 + x] = color;
    }
    VkBuffer staging = VK_NULL_HANDLE; VkDeviceMemory staging_memory = VK_NULL_HANDLE;
    if (!create_buffer(r, sizeof(pixels), VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                       &staging, &staging_memory)) return false;
    void *mapped; vkMapMemory(r->device, staging_memory, 0, sizeof(pixels), 0, &mapped);
    memcpy(mapped, pixels, sizeof(pixels)); vkUnmapMemory(r->device, staging_memory);
    VkImageCreateInfo image = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = {32, 16, 1}, .mipLevels = 1, .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED};
    if (vkCreateImage(r->device, &image, NULL, &r->atlas) != VK_SUCCESS) return false;
    VkMemoryRequirements req; vkGetImageMemoryRequirements(r->device, r->atlas, &req);
    VkMemoryAllocateInfo allocation = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = req.size, .memoryTypeIndex = memory_type(r, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
    if (vkAllocateMemory(r->device, &allocation, NULL, &r->atlas_memory) != VK_SUCCESS) return false;
    vkBindImageMemory(r->device, r->atlas, r->atlas_memory, 0);
    Upload upload = {staging}; immediate_submit(r, record_upload, &upload);
    vkDestroyBuffer(r->device, staging, NULL); vkFreeMemory(r->device, staging_memory, NULL);
    VkImageViewCreateInfo view = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = r->atlas,
        .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = image.format,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    if (vkCreateImageView(r->device, &view, NULL, &r->atlas_view) != VK_SUCCESS) return false;
    VkSamplerCreateInfo sampler = {.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_NEAREST, .minFilter = VK_FILTER_NEAREST,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .maxLod = 0};
    return vkCreateSampler(r->device, &sampler, NULL, &r->sampler) == VK_SUCCESS;
}

Renderer *renderer_create(SDL_Window *window) {
    Renderer *r = calloc(1, sizeof(*r));
    const char **extensions = NULL;
    if (!r) return NULL;
    r->window = window;
    unsigned extension_count = 0;
    if (!SDL_Vulkan_GetInstanceExtensions(window, &extension_count, NULL)) goto fail;
    extensions = calloc(extension_count + 1, sizeof(*extensions));
    SDL_Vulkan_GetInstanceExtensions(window, &extension_count, extensions);
#ifdef __APPLE__
    extensions[extension_count++] = VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME;
#endif
    VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "Sideways",
                              .applicationVersion = VK_MAKE_VERSION(0,1,0), .apiVersion = VK_API_VERSION_1_1};
    VkInstanceCreateInfo instance = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &app,
        .enabledExtensionCount = extension_count, .ppEnabledExtensionNames = extensions};
#ifdef __APPLE__
    instance.flags = VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
#endif
    VK_TRY(vkCreateInstance(&instance, NULL, &r->instance)); free(extensions); extensions = NULL;
    if (!SDL_Vulkan_CreateSurface(window, r->instance, &r->surface)) goto fail;
    uint32_t device_count = 0; VK_TRY(vkEnumeratePhysicalDevices(r->instance, &device_count, NULL));
    VkPhysicalDevice *devices = calloc(device_count, sizeof(*devices));
    VK_TRY(vkEnumeratePhysicalDevices(r->instance, &device_count, devices));
    for (uint32_t d = 0; d < device_count && !r->physical; ++d) {
        uint32_t count = 0; vkGetPhysicalDeviceQueueFamilyProperties(devices[d], &count, NULL);
        VkQueueFamilyProperties *queues = calloc(count, sizeof(*queues));
        vkGetPhysicalDeviceQueueFamilyProperties(devices[d], &count, queues);
        for (uint32_t q = 0; q < count; ++q) {
            VkBool32 present = VK_FALSE; vkGetPhysicalDeviceSurfaceSupportKHR(devices[d], q, r->surface, &present);
            if ((queues[q].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) { r->physical = devices[d]; r->queue_family = q; break; }
        }
        free(queues);
    }
    free(devices); if (!r->physical) goto fail;
    float priority = 1.0f;
    VkDeviceQueueCreateInfo queue = {.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = r->queue_family, .queueCount = 1, .pQueuePriorities = &priority};
    const char *device_extensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME,
#ifdef __APPLE__
        "VK_KHR_portability_subset"
#endif
    };
    VkDeviceCreateInfo device = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &queue,
        .enabledExtensionCount = (uint32_t)(sizeof(device_extensions) / sizeof(device_extensions[0])),
        .ppEnabledExtensionNames = device_extensions};
    VK_TRY(vkCreateDevice(r->physical, &device, NULL, &r->device));
    vkGetDeviceQueue(r->device, r->queue_family, 0, &r->queue);
    VkCommandPoolCreateInfo pool = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = r->queue_family};
    VK_TRY(vkCreateCommandPool(r->device, &pool, NULL, &r->command_pool));
    VkCommandBufferAllocateInfo command = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = r->command_pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1};
    VK_TRY(vkAllocateCommandBuffers(r->device, &command, &r->command));
    VkDescriptorSetLayoutBinding atlas_binding = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL};
    VkDescriptorSetLayoutCreateInfo descriptor_layout = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 1, .pBindings = &atlas_binding};
    VK_TRY(vkCreateDescriptorSetLayout(r->device, &descriptor_layout, NULL, &r->descriptor_layout));
    if (!create_atlas(r)) goto fail;
    VkDescriptorPoolSize pool_size = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1};
    VkDescriptorPoolCreateInfo descriptor_pool = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &pool_size};
    VK_TRY(vkCreateDescriptorPool(r->device, &descriptor_pool, NULL, &r->descriptor_pool));
    VkDescriptorSetAllocateInfo set = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = r->descriptor_pool, .descriptorSetCount = 1, .pSetLayouts = &r->descriptor_layout};
    VK_TRY(vkAllocateDescriptorSets(r->device, &set, &r->descriptor_set));
    VkDescriptorImageInfo image_info = {r->sampler, r->atlas_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet write = {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = r->descriptor_set,
        .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        .pImageInfo = &image_info};
    vkUpdateDescriptorSets(r->device, 1, &write, 0, NULL);
    r->vertex_capacity = GAME_MAX_SPRITES * 6 * sizeof(Vertex);
    if (!create_buffer(r, r->vertex_capacity, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
        &r->vertex_buffer, &r->vertex_memory)) goto fail;
    VkSemaphoreCreateInfo semaphore = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    VkFenceCreateInfo fence = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, .flags = VK_FENCE_CREATE_SIGNALED_BIT};
    VK_TRY(vkCreateSemaphore(r->device, &semaphore, NULL, &r->acquired));
    VK_TRY(vkCreateSemaphore(r->device, &semaphore, NULL, &r->complete));
    VK_TRY(vkCreateFence(r->device, &fence, NULL, &r->fence));
    if (!create_swapchain(r) || !create_pipeline(r)) goto fail;
    return r;
fail:
    fprintf(stderr, "Renderer initialization failed. Is MoltenVK installed?\n");
    free(extensions); renderer_destroy(r); return NULL;
}

bool renderer_draw(Renderer *r, const Scene *scene) {
    vkWaitForFences(r->device, 1, &r->fence, VK_TRUE, UINT64_MAX);
    uint32_t image_index;
    VkResult acquired = vkAcquireNextImageKHR(r->device, r->swapchain, UINT64_MAX, r->acquired, VK_NULL_HANDLE, &image_index);
    if (acquired == VK_ERROR_OUT_OF_DATE_KHR) return rebuild_swapchain(r);
    if (acquired != VK_SUCCESS && acquired != VK_SUBOPTIMAL_KHR) return false;
    vkResetFences(r->device, 1, &r->fence);

    Vertex *vertices; vkMapMemory(r->device, r->vertex_memory, 0, r->vertex_capacity, 0, (void **)&vertices);
    for (size_t i = 0; i < scene->count; ++i) {
        const Sprite *s = &scene->sprites[i];
        float left = s->flip_x ? s->u1 : s->u0, right = s->flip_x ? s->u0 : s->u1;
        Vertex quad[6] = {
            {s->x,s->y,left,s->v0,s->r,s->g,s->b,s->a}, {s->x+s->w,s->y,right,s->v0,s->r,s->g,s->b,s->a},
            {s->x+s->w,s->y+s->h,right,s->v1,s->r,s->g,s->b,s->a}, {s->x,s->y,left,s->v0,s->r,s->g,s->b,s->a},
            {s->x+s->w,s->y+s->h,right,s->v1,s->r,s->g,s->b,s->a}, {s->x,s->y+s->h,left,s->v1,s->r,s->g,s->b,s->a}};
        if (s->rotation != 0.0f) {
            float center_x = s->x + s->w * 0.5f;
            float center_y = s->y + s->h * 0.5f;
            float sine = sinf(s->rotation), cosine = cosf(s->rotation);
            for (int v = 0; v < 6; ++v) {
                float x = quad[v].x - center_x, y = quad[v].y - center_y;
                quad[v].x = center_x + x * cosine - y * sine;
                quad[v].y = center_y + x * sine + y * cosine;
            }
        }
        memcpy(vertices + i * 6, quad, sizeof(quad));
    }
    vkUnmapMemory(r->device, r->vertex_memory);
    vkResetCommandBuffer(r->command, 0);
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    vkBeginCommandBuffer(r->command, &begin);
    VkClearValue clear = {.color = {{scene->clear_r, scene->clear_g, scene->clear_b, 1}}};
    VkRenderPassBeginInfo pass = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
        .renderPass = r->render_pass, .framebuffer = r->framebuffers[image_index],
        .renderArea = {{0,0}, r->extent}, .clearValueCount = 1, .pClearValues = &clear};
    vkCmdBeginRenderPass(r->command, &pass, VK_SUBPASS_CONTENTS_INLINE);
    VkViewport viewport = {0, 0, (float)r->extent.width, (float)r->extent.height, 0, 1};
    VkRect2D scissor = {{0,0}, r->extent};
    vkCmdSetViewport(r->command, 0, 1, &viewport); vkCmdSetScissor(r->command, 0, 1, &scissor);
    vkCmdBindPipeline(r->command, VK_PIPELINE_BIND_POINT_GRAPHICS, r->pipeline);
    vkCmdBindDescriptorSets(r->command, VK_PIPELINE_BIND_POINT_GRAPHICS, r->pipeline_layout, 0, 1, &r->descriptor_set, 0, NULL);
    VkDeviceSize offset = 0; vkCmdBindVertexBuffers(r->command, 0, 1, &r->vertex_buffer, &offset);
    float virtual_size[2] = {180.0f * (float)r->extent.width / (float)r->extent.height, 180.0f};
    vkCmdPushConstants(r->command, r->pipeline_layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(virtual_size), virtual_size);
    vkCmdDraw(r->command, (uint32_t)scene->count * 6, 1, 0, 0);
    vkCmdEndRenderPass(r->command); vkEndCommandBuffer(r->command);
    VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .waitSemaphoreCount = 1,
        .pWaitSemaphores = &r->acquired, .pWaitDstStageMask = &wait_stage,
        .commandBufferCount = 1, .pCommandBuffers = &r->command,
        .signalSemaphoreCount = 1, .pSignalSemaphores = &r->complete};
    if (vkQueueSubmit(r->queue, 1, &submit, r->fence) != VK_SUCCESS) return false;
    VkPresentInfoKHR present = {.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, .waitSemaphoreCount = 1,
        .pWaitSemaphores = &r->complete, .swapchainCount = 1, .pSwapchains = &r->swapchain, .pImageIndices = &image_index};
    VkResult result = vkQueuePresentKHR(r->queue, &present);
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR || acquired == VK_SUBOPTIMAL_KHR) return rebuild_swapchain(r);
    return result == VK_SUCCESS;
}

void renderer_destroy(Renderer *r) {
    if (!r) return;
    if (r->device) vkDeviceWaitIdle(r->device);
    destroy_swapchain(r);
    if (r->device) {
        if (r->fence) vkDestroyFence(r->device, r->fence, NULL);
        if (r->complete) vkDestroySemaphore(r->device, r->complete, NULL);
        if (r->acquired) vkDestroySemaphore(r->device, r->acquired, NULL);
        if (r->vertex_buffer) vkDestroyBuffer(r->device, r->vertex_buffer, NULL);
        if (r->vertex_memory) vkFreeMemory(r->device, r->vertex_memory, NULL);
        if (r->descriptor_pool) vkDestroyDescriptorPool(r->device, r->descriptor_pool, NULL);
        if (r->sampler) vkDestroySampler(r->device, r->sampler, NULL);
        if (r->atlas_view) vkDestroyImageView(r->device, r->atlas_view, NULL);
        if (r->atlas) vkDestroyImage(r->device, r->atlas, NULL);
        if (r->atlas_memory) vkFreeMemory(r->device, r->atlas_memory, NULL);
        if (r->descriptor_layout) vkDestroyDescriptorSetLayout(r->device, r->descriptor_layout, NULL);
        if (r->command_pool) vkDestroyCommandPool(r->device, r->command_pool, NULL);
        vkDestroyDevice(r->device, NULL);
    }
    if (r->surface && r->instance) vkDestroySurfaceKHR(r->instance, r->surface, NULL);
    if (r->instance) vkDestroyInstance(r->instance, NULL);
    free(r);
}
