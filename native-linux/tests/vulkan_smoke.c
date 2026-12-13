/* Native SDK and Vulkan driver smoke with synthetic data. djultra64. */
#include "d3d8_combiners.h"
#include <vulkan/vulkan.h>
#include "pc_gpu.h"
#include <shaderc/shaderc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern UINT d3d8_format_bpp(D3DFORMAT fmt);

static VkResult allocate_memory(VkPhysicalDevice physical, VkDevice device,
                                VkMemoryRequirements requirements,
                                VkMemoryPropertyFlags flags, VkDeviceMemory *memory)
{
    VkPhysicalDeviceMemoryProperties properties;
    vkGetPhysicalDeviceMemoryProperties(physical, &properties);
    for (uint32_t i = 0; i < properties.memoryTypeCount; ++i) {
        if ((requirements.memoryTypeBits & (UINT32_C(1) << i)) &&
            (properties.memoryTypes[i].propertyFlags & flags) == flags) {
            VkMemoryAllocateInfo info = {.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                .allocationSize=requirements.size, .memoryTypeIndex=i};
            return vkAllocateMemory(device, &info, NULL, memory);
        }
    }
    return VK_ERROR_FEATURE_NOT_PRESENT;
}

static VkShaderModule compile_glsl(VkDevice device, shaderc_compiler_t compiler,
                                   shaderc_shader_kind kind, const char *source,
                                   const char *filename)
{
    shaderc_compilation_result_t result = shaderc_compile_into_spv(
        compiler, source, strlen(source), kind, filename, "main", NULL);
    VkShaderModule module = VK_NULL_HANDLE;
    if (!result)
        return module;
    if (shaderc_result_get_compilation_status(result) == shaderc_compilation_status_success) {
        VkShaderModuleCreateInfo info = {.sType=VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
            .codeSize=shaderc_result_get_length(result),
            .pCode=(const uint32_t *)shaderc_result_get_bytes(result)};
        if (vkCreateShaderModule(device, &info, NULL, &module) != VK_SUCCESS)
            module = VK_NULL_HANDLE;
    } else {
        fprintf(stderr, "%s\n", shaderc_result_get_error_message(result));
    }
    shaderc_result_release(result);
    return module;
}

static int verify_draw_readback(VkPhysicalDevice physical, VkDevice device, uint32_t family,
                                VkShaderModule vertex, VkShaderModule fragment, VkExtent2D extent)
{
    const VkDeviceSize bytes = (VkDeviceSize)extent.width * extent.height * 4;
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkRenderPass pass = VK_NULL_HANDLE;
    VkFramebuffer framebuffer = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkBuffer readback = VK_NULL_HANDLE;
    VkDeviceMemory image_memory = VK_NULL_HANDLE, readback_memory = VK_NULL_HANDLE;
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer commands;
    VkQueue queue;
    void *mapped = NULL;
    int ok = 0;

    VkImageCreateInfo image_info = {.sType=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType=VK_IMAGE_TYPE_2D, .format=VK_FORMAT_R8G8B8A8_UNORM,
        .extent={extent.width, extent.height, 1}, .mipLevels=1, .arrayLayers=1,
        .samples=VK_SAMPLE_COUNT_1_BIT, .tiling=VK_IMAGE_TILING_OPTIMAL,
        .usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT};
    VkBufferCreateInfo buffer_info = {.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size=bytes, .usage=VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    if (vkCreateImage(device, &image_info, NULL, &image) != VK_SUCCESS ||
        vkCreateBuffer(device, &buffer_info, NULL, &readback) != VK_SUCCESS) goto done;

    VkMemoryRequirements requirements;
    vkGetImageMemoryRequirements(device, image, &requirements);
    if (allocate_memory(physical, device, requirements, 0, &image_memory) != VK_SUCCESS ||
        vkBindImageMemory(device, image, image_memory, 0) != VK_SUCCESS) goto done;
    vkGetBufferMemoryRequirements(device, readback, &requirements);
    if (allocate_memory(physical, device, requirements, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &readback_memory) != VK_SUCCESS ||
        vkBindBufferMemory(device, readback, readback_memory, 0) != VK_SUCCESS) goto done;

    VkImageViewCreateInfo view_info = {.sType=VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image=image, .viewType=VK_IMAGE_VIEW_TYPE_2D, .format=image_info.format,
        .subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    VkAttachmentDescription attachment = {.format=image_info.format, .samples=image_info.samples,
        .loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp=VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout=VK_IMAGE_LAYOUT_UNDEFINED, .finalLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL};
    VkAttachmentReference color_attachment = {.attachment=0, .layout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass = {.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS,
        .colorAttachmentCount=1, .pColorAttachments=&color_attachment};
    VkSubpassDependency readback_dependency = {.srcSubpass=0, .dstSubpass=VK_SUBPASS_EXTERNAL,
        .srcStageMask=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        .dstStageMask=VK_PIPELINE_STAGE_TRANSFER_BIT,
        .srcAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, .dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT};
    VkRenderPassCreateInfo pass_info = {.sType=VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
        .attachmentCount=1, .pAttachments=&attachment, .subpassCount=1, .pSubpasses=&subpass,
        .dependencyCount=1, .pDependencies=&readback_dependency};
    VkPipelineLayoutCreateInfo layout_info = {.sType=VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    if (vkCreateImageView(device, &view_info, NULL, &view) != VK_SUCCESS ||
        vkCreateRenderPass(device, &pass_info, NULL, &pass) != VK_SUCCESS ||
        vkCreatePipelineLayout(device, &layout_info, NULL, &layout) != VK_SUCCESS) goto done;
    VkFramebufferCreateInfo framebuffer_info = {.sType=VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
        .renderPass=pass, .attachmentCount=1, .pAttachments=&view,
        .width=extent.width, .height=extent.height, .layers=1};
    if (vkCreateFramebuffer(device, &framebuffer_info, NULL, &framebuffer) != VK_SUCCESS) goto done;

    VkPipelineShaderStageCreateInfo stages[] = {
        {.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage=VK_SHADER_STAGE_VERTEX_BIT,
         .module=vertex, .pName="main"},
        {.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage=VK_SHADER_STAGE_FRAGMENT_BIT,
         .module=fragment, .pName="main"},
    };
    VkPipelineVertexInputStateCreateInfo vertex_input = {
        .sType=VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo assembly = {
        .sType=VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    const uint32_t split = extent.width / 2;
    VkViewport viewport = {.width=(float)extent.width, .height=(float)extent.height, .maxDepth=1.0f};
    VkRect2D scissor = {.offset={(int32_t)split, 0}, .extent={extent.width - split, extent.height}};
    VkPipelineViewportStateCreateInfo viewport_state = {.sType=VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount=1, .pViewports=&viewport, .scissorCount=1, .pScissors=&scissor};
    VkPipelineRasterizationStateCreateInfo raster = {.sType=VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode=VK_POLYGON_MODE_FILL, .lineWidth=1.0f};
    VkPipelineMultisampleStateCreateInfo sampling = {.sType=VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples=VK_SAMPLE_COUNT_1_BIT};
    VkPipelineColorBlendAttachmentState write_color = {
        .colorWriteMask=VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT};
    VkPipelineColorBlendStateCreateInfo blend = {.sType=VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount=1, .pAttachments=&write_color};
    VkGraphicsPipelineCreateInfo pipeline_info = {.sType=VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .stageCount=2, .pStages=stages, .pVertexInputState=&vertex_input, .pInputAssemblyState=&assembly,
        .pViewportState=&viewport_state, .pRasterizationState=&raster, .pMultisampleState=&sampling,
        .pColorBlendState=&blend, .layout=layout, .renderPass=pass};
    if (vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pipeline_info, NULL, &pipeline) != VK_SUCCESS) goto done;

    VkCommandPoolCreateInfo pool_info = {.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .queueFamilyIndex=family, .flags=VK_COMMAND_POOL_CREATE_TRANSIENT_BIT};
    if (vkCreateCommandPool(device, &pool_info, NULL, &pool) != VK_SUCCESS) goto done;
    VkCommandBufferAllocateInfo commands_info = {.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool=pool, .level=VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount=1};
    VkCommandBufferBeginInfo begin = {.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    if (vkAllocateCommandBuffers(device, &commands_info, &commands) != VK_SUCCESS ||
        vkBeginCommandBuffer(commands, &begin) != VK_SUCCESS) goto done;

    const VkClearValue clear = {.color.float32={1.0f, 0.0f, 1.0f, 1.0f}};
    VkRenderPassBeginInfo render = {.sType=VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
        .renderPass=pass, .framebuffer=framebuffer, .renderArea={{0, 0}, extent},
        .clearValueCount=1, .pClearValues=&clear};
    vkCmdBeginRenderPass(commands, &render, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    vkCmdDraw(commands, 3, 1, 0, 0);
    vkCmdEndRenderPass(commands);
    const VkBufferImageCopy region = {.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .imageExtent={extent.width, extent.height, 1}};
    vkCmdCopyImageToBuffer(commands, image, attachment.finalLayout, readback, 1, &region);
    VkMemoryBarrier host_barrier = {.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask=VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                         0, 1, &host_barrier, 0, NULL, 0, NULL);
    if (vkEndCommandBuffer(commands) != VK_SUCCESS) goto done;

    VkSubmitInfo submit = {.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount=1, .pCommandBuffers=&commands};
    vkGetDeviceQueue(device, family, 0, &queue);
    if (vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE) != VK_SUCCESS ||
        vkQueueWaitIdle(queue) != VK_SUCCESS ||
        vkMapMemory(device, readback_memory, 0, bytes, 0, &mapped) != VK_SUCCESS) goto done;
    const uint8_t background[] = {255, 0, 255, 255}, triangles[] = {0, 255, 0, 255};
    for (size_t pixel = 0; pixel < bytes / sizeof background; ++pixel) {
        const uint8_t *expected = pixel % extent.width < split ? background : triangles;
        if (memcmp((uint8_t *)mapped + pixel * sizeof background, expected, sizeof background)) {
            fprintf(stderr, "Unexpected Vulkan pixel at %zu,%zu in %ux%u image\n",
                    pixel % extent.width, pixel / extent.width, extent.width, extent.height);
            goto done;
        }
    }
    ok = 1;
done:
    if (mapped) vkUnmapMemory(device, readback_memory);
    if (pool) vkDestroyCommandPool(device, pool, NULL);
    if (pipeline) vkDestroyPipeline(device, pipeline, NULL);
    if (layout) vkDestroyPipelineLayout(device, layout, NULL);
    if (framebuffer) vkDestroyFramebuffer(device, framebuffer, NULL);
    if (pass) vkDestroyRenderPass(device, pass, NULL);
    if (view) vkDestroyImageView(device, view, NULL);
    if (readback) vkDestroyBuffer(device, readback, NULL);
    if (image) vkDestroyImage(device, image, NULL);
    if (readback_memory) vkFreeMemory(device, readback_memory, NULL);
    if (image_memory) vkFreeMemory(device, image_memory, NULL);
    return ok;
}

int main(void)
{
    int status=1;
    NV2ACombinerState state={0};
    char text[65536];
    shaderc_compiler_t compiler=NULL;
    shaderc_compile_options_t options=NULL;
    shaderc_compilation_result_t result=NULL;
    VkInstance instance=VK_NULL_HANDLE;
    VkDevice device=VK_NULL_HANDLE;
    VkShaderModule module=VK_NULL_HANDLE, vertex=VK_NULL_HANDLE, fragment=VK_NULL_HANDLE;
    PcGpu gpu;
    VkApplicationInfo app={.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName="Max Spin native Vulkan smoke",
        .pEngineName="djultra64 / xboxrecomp",.apiVersion=VK_API_VERSION_1_1};
    VkInstanceCreateInfo ici={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,.pApplicationInfo=&app};
    if(sizeof(DWORD)!=4 || sizeof(void*)!=8 || d3d8_format_bpp(D3DFMT_A8R8G8B8)!=32 ||
       d3d8_format_bpp(D3DFMT_R5G6B5)!=16) goto done;
    int bytes=d3d8_combiners_generate_hlsl(&state,text,sizeof text);
    if(bytes<=0 || bytes>=(int)sizeof text) goto done;
    compiler=shaderc_compiler_initialize();
    options=shaderc_compile_options_initialize();
    if(!compiler || !options) goto done;
    shaderc_compile_options_set_source_language(options,shaderc_source_language_hlsl);
    shaderc_compile_options_set_hlsl_io_mapping(options,true);
    result=shaderc_compile_into_spv(compiler,text,(size_t)bytes,shaderc_fragment_shader,
        "actual_combiner.hlsl","main",options);
    if(!result || shaderc_result_get_compilation_status(result)!=shaderc_compilation_status_success){
        if(result)fprintf(stderr,"shaderc: %s\n",shaderc_result_get_error_message(result));
        goto done;
    }
    if(vkCreateInstance(&ici,NULL,&instance)!=VK_SUCCESS ||
       !pc_gpu_choose(instance,VK_NULL_HANDLE,0,&gpu))goto done;
    VkPhysicalDevice selected=gpu.device;
    VkPhysicalDeviceProperties properties=gpu.properties;
    uint32_t family=gpu.family;
    float priority=1.f;
    VkDeviceQueueCreateInfo qci={.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex=family,.queueCount=1,.pQueuePriorities=&priority};
    VkDeviceCreateInfo dci={.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .queueCreateInfoCount=1,.pQueueCreateInfos=&qci};
    if(vkCreateDevice(selected,&dci,NULL,&device)!=VK_SUCCESS)goto done;
    VkShaderModuleCreateInfo sci={.sType=VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize=shaderc_result_get_length(result),.pCode=(const uint32_t*)shaderc_result_get_bytes(result)};
    if(vkCreateShaderModule(device,&sci,NULL,&module)!=VK_SUCCESS)goto done;
    const char *vertex_source = "#version 450\n"
        "const vec2 corners[3] = vec2[](vec2(-1,-1),vec2(3,-1),vec2(-1,3));\n"
        "void main() { gl_Position = vec4(corners[gl_VertexIndex],0,1); }";
    const char *fragment_source = "#version 450\n"
        "layout(location=0) out vec4 color;\n"
        "void main() { color = vec4(0,1,0,1); }";
    vertex = compile_glsl(device, compiler, shaderc_vertex_shader, vertex_source, "triangle.vert");
    fragment = compile_glsl(device, compiler, shaderc_fragment_shader, fragment_source, "color.frag");
    if(!vertex || !fragment ||
       !verify_draw_readback(selected,device,family,vertex,fragment,(VkExtent2D){4,3}) ||
       !verify_draw_readback(selected,device,family,vertex,fragment,(VkExtent2D){7,5})){
        fputs("Vulkan RGBA8 draw/readback failed\n",stderr);
        goto done;
    }
    printf("PASS Vulkan x64: combiner HLSL %d bytes -> SPIR-V %zu bytes and 47 rendered pixels on %s\n",
        bytes,sci.codeSize,properties.deviceName);
    status=0;
done:
    if(status)fputs("FAIL native renderer smoke\n",stderr);
    if(fragment)vkDestroyShaderModule(device,fragment,NULL);
    if(vertex)vkDestroyShaderModule(device,vertex,NULL);
    if(module)vkDestroyShaderModule(device,module,NULL);
    if(device)vkDestroyDevice(device,NULL);
    if(instance)vkDestroyInstance(instance,NULL);
    if(result)shaderc_result_release(result);
    if(options)shaderc_compile_options_release(options);
    if(compiler)shaderc_compiler_release(compiler);
    return status;
}
