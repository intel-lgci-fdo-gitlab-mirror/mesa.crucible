// Copyright 2026 Intel Corporation
// SPDX-License-Identifier: MIT

#include "tapi/t.h"

#include "src/tests/bug/gitlab-16957-spirv.h"

/* This is a test for https://gitlab.freedesktop.org/mesa/mesa/-/issues/16957
 *
 * A mesh shader and a fragment shader are compiled independently as
 * graphics pipeline libraries. The mesh shader writes 2 per-primitive
 * outputs, while the fragment shader only declares and reads the second
 * one.
 */

#define GET_DEVICE_FUNCTION_PTR(name) \
    PFN_##name name = (PFN_##name)vkGetDeviceProcAddr(t_device, #name); \
    t_assert(name != NULL);

static VkPipeline
create_library(const VkGraphicsPipelineCreateInfo *base_info,
               VkGraphicsPipelineLibraryFlagsEXT lib_flags)
{
    VkGraphicsPipelineLibraryCreateInfoEXT lib_info = {
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_LIBRARY_CREATE_INFO_EXT,
        .flags = lib_flags,
    };

    VkGraphicsPipelineCreateInfo info = *base_info;
    info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    info.pNext = &lib_info;
    info.flags = VK_PIPELINE_CREATE_LIBRARY_BIT_KHR;

    VkPipeline pipeline;
    VkResult result = vkCreateGraphicsPipelines(t_device, t_pipeline_cache,
                                                1, &info, NULL, &pipeline);
    t_assert(result == VK_SUCCESS);
    t_cleanup_push_vk_pipeline(t_device, pipeline);

    return pipeline;
}

static void
test(void)
{
    t_require_ext("VK_EXT_mesh_shader");
    t_require_ext("VK_KHR_pipeline_library");
    t_require_ext("VK_EXT_graphics_pipeline_library");

    VkShaderModule mesh = qoCreateShaderModuleGLSL(t_device, MESH,
        QO_EXTENSION GL_EXT_mesh_shader : require
        QO_TARGET_ENV spirv1.4
        layout(local_size_x = 1) in;
        layout(max_vertices = 4) out;
        layout(max_primitives = 2) out;
        layout(triangles) out;

        perprimitiveEXT layout(location = 0) out vec4 prim_a[];
        perprimitiveEXT layout(location = 1) out vec4 prim_b[];

        void main()
        {
            SetMeshOutputsEXT(4, 2);

            gl_MeshVerticesEXT[0].gl_Position = vec4(-1.0, -1.0, 0.0, 1.0);
            gl_MeshVerticesEXT[1].gl_Position = vec4( 1.0, -1.0, 0.0, 1.0);
            gl_MeshVerticesEXT[2].gl_Position = vec4(-1.0,  1.0, 0.0, 1.0);
            gl_MeshVerticesEXT[3].gl_Position = vec4( 1.0,  1.0, 0.0, 1.0);

            gl_PrimitiveTriangleIndicesEXT[0] = uvec3(0, 1, 2);
            gl_PrimitiveTriangleIndicesEXT[1] = uvec3(1, 3, 2);

            /* Not read by the fragment shader. */
            prim_a[0] = vec4(1.0, 0.0, 0.0, 1.0);
            prim_a[1] = vec4(1.0, 0.0, 0.0, 1.0);

            prim_b[0] = vec4(0.0, 1.0, 0.0, 1.0);
            prim_b[1] = vec4(0.0, 1.0, 0.0, 1.0);
        }
    );

    VkShaderModule fs = qoCreateShaderModuleGLSL(t_device, FRAGMENT,
        QO_EXTENSION GL_EXT_mesh_shader : require
        QO_TARGET_ENV spirv1.4
        perprimitiveEXT layout(location = 1) in vec4 in_b;
        layout(location = 0) out vec4 out_color;

        void main()
        {
            out_color = in_b;
        }
    );

    VkPipelineLayout layout = qoCreatePipelineLayout(t_device);

    /* Pre-rasterization shader state: mesh shader only. */
    VkPipeline pre_raster_lib = create_library(
        &(VkGraphicsPipelineCreateInfo) {
            .stageCount = 1,
            .pStages = (VkPipelineShaderStageCreateInfo[]) {
                {
                    .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                    .stage = VK_SHADER_STAGE_MESH_BIT_EXT,
                    .module = mesh,
                    .pName = "main",
                },
            },
            .pViewportState = &(VkPipelineViewportStateCreateInfo) {
                .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
                .viewportCount = 1,
                .pViewports = &(VkViewport) {
                    .x = 0, .y = 0,
                    .width = t_width, .height = t_height,
                    .minDepth = 0.0f, .maxDepth = 1.0f,
                },
                .scissorCount = 1,
                .pScissors = &(VkRect2D) { { 0, 0 }, { t_width, t_height } },
            },
            .pRasterizationState = &(VkPipelineRasterizationStateCreateInfo) {
                QO_PIPELINE_RASTERIZATION_STATE_CREATE_INFO_DEFAULTS,
            },
            .layout = layout,
            .renderPass = t_render_pass,
            .subpass = 0,
        },
        VK_GRAPHICS_PIPELINE_LIBRARY_PRE_RASTERIZATION_SHADERS_BIT_EXT);

    /* Fragment shader state. */
    VkPipeline fs_lib = create_library(
        &(VkGraphicsPipelineCreateInfo) {
            .stageCount = 1,
            .pStages = (VkPipelineShaderStageCreateInfo[]) {
                {
                    .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                    .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
                    .module = fs,
                    .pName = "main",
                },
            },
            .pMultisampleState = &(VkPipelineMultisampleStateCreateInfo) {
                QO_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO_DEFAULTS,
            },
            .pDepthStencilState = &(VkPipelineDepthStencilStateCreateInfo) {
                QO_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO_DEFAULTS,
            },
            .layout = layout,
            .renderPass = t_render_pass,
            .subpass = 0,
        },
        VK_GRAPHICS_PIPELINE_LIBRARY_FRAGMENT_SHADER_BIT_EXT);

    /* Fragment output interface state. */
    VkPipeline fo_lib = create_library(
        &(VkGraphicsPipelineCreateInfo) {
            .pMultisampleState = &(VkPipelineMultisampleStateCreateInfo) {
                QO_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO_DEFAULTS,
            },
            .pColorBlendState = &(VkPipelineColorBlendStateCreateInfo) {
                QO_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO_DEFAULTS,
                .attachmentCount = 1,
                .pAttachments = (VkPipelineColorBlendAttachmentState[]) {
                    { QO_PIPELINE_COLOR_BLEND_ATTACHMENT_STATE_DEFAULTS },
                },
            },
            .renderPass = t_render_pass,
            .subpass = 0,
        },
        VK_GRAPHICS_PIPELINE_LIBRARY_FRAGMENT_OUTPUT_INTERFACE_BIT_EXT);

    /* Link the libraries. No vertex input interface is needed with mesh
     * shaders.
     */
    VkPipeline libs[] = { pre_raster_lib, fs_lib, fo_lib };
    VkPipeline pipeline;
    VkResult result = vkCreateGraphicsPipelines(t_device, t_pipeline_cache, 1,
        &(VkGraphicsPipelineCreateInfo) {
            .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
            .pNext = &(VkPipelineLibraryCreateInfoKHR) {
                .sType = VK_STRUCTURE_TYPE_PIPELINE_LIBRARY_CREATE_INFO_KHR,
                .libraryCount = ARRAY_LENGTH(libs),
                .pLibraries = libs,
            },
            .layout = layout,
        }, NULL, &pipeline);
    t_assert(result == VK_SUCCESS);
    t_cleanup_push_vk_pipeline(t_device, pipeline);

    vkCmdBeginRenderPass(t_cmd_buffer,
        &(VkRenderPassBeginInfo) {
            .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
            .renderPass = t_render_pass,
            .framebuffer = t_framebuffer,
            .renderArea = { { 0, 0 }, { t_width, t_height } },
            .clearValueCount = 1,
            .pClearValues = (VkClearValue[]) {
                { .color = { .float32 = { 0.0, 0.0, 0.0, 1.0 } } },
            },
        }, VK_SUBPASS_CONTENTS_INLINE);

    vkCmdBindPipeline(t_cmd_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);

    GET_DEVICE_FUNCTION_PTR(vkCmdDrawMeshTasksEXT);
    vkCmdDrawMeshTasksEXT(t_cmd_buffer, 1, 1, 1);

    vkCmdEndRenderPass(t_cmd_buffer);
    qoEndCommandBuffer(t_cmd_buffer);
    qoQueueSubmit(t_queue, 1, &t_cmd_buffer, VK_NULL_HANDLE);
}

test_define {
    .name = "bug.gitlab-16957",
    .api_version = VK_API_VERSION_1_1,
    .start = test,
    .image_filename = "32x32-green.ref.png",
    .features = {
      .meshShader = true,
      .graphicsPipelineLibrary = true,
    },
};
