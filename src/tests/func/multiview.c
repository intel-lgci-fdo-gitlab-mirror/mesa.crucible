// Copyright 2018 Intel Corporation
//
// Permission is hereby granted, free of charge, to any person obtaining a
// copy of this software and associated documentation files (the "Software"),
// to deal in the Software without restriction, including without limitation
// the rights to use, copy, modify, merge, publish, distribute, sublicense,
// and/or sell copies of the Software, and to permit persons to whom the
// Software is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice (including the next
// paragraph) shall be included in all copies or substantial portions of the
// Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
// THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
// FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
// IN THE SOFTWARE.

#include "tapi/t.h"
#include "util/string.h"
#include "util/cru_format.h"

#include "src/tests/func/multiview-spirv.h"

// Use VK_KHR_multiview to write various triangles to different views
// with different positions.

struct params {
    unsigned view_count;
    unsigned view_mask;
};

static void
test_multiview()
{
    t_require_ext("VK_KHR_multiview");

    const struct params *params = t_user_data;

    VkRenderPass pass = qoCreateRenderPass(t_device,
        .pNext = &(VkRenderPassMultiviewCreateInfo) {
            .sType = VK_STRUCTURE_TYPE_RENDER_PASS_MULTIVIEW_CREATE_INFO,
            .subpassCount = 1,
            .pViewMasks = (uint32_t[]) { params->view_mask },
        },
        .attachmentCount = 1,
        .pAttachments = (VkAttachmentDescription[]) {
            {
                QO_ATTACHMENT_DESCRIPTION_DEFAULTS,
                .format = VK_FORMAT_R8G8B8A8_UNORM,
                .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
                .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
            },
        },
        .subpassCount = 1,
        .pSubpasses = (VkSubpassDescription[]) {
            {
                QO_SUBPASS_DESCRIPTION_DEFAULTS,
                .colorAttachmentCount = 1,
                .pColorAttachments = (VkAttachmentReference[]) {
                    {
                        .attachment = 0,
                        .layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    },
                },
            }
        });

    VkShaderModule vs = qoCreateShaderModuleGLSL(t_device, VERTEX,
        QO_EXTENSION GL_EXT_multiview : enable

        layout(location = 0) in vec4 in_position;
        layout(location = 1) in vec4 in_color;

        layout(location = 0) out vec4 v_color;
        layout(location = 1) out float v_check;

        vec4 displacement[6] = vec4[](
            vec4( 0.0,  0.0, 0, 0),
            vec4( 0.2,  0.2, 0, 0),
            vec4( 0.4,  0.3, 0, 0),
            vec4(-0.2, -0.2, 0, 0),
            vec4(-0.4,  0.3, 0, 0),
            vec4( 0.4, -0.3, 0, 0)
        );

        void main()
        {
            gl_Position = in_position + displacement[gl_ViewIndex];
            v_color = in_color;
            v_check = 22;
        }
    );

    VkShaderModule fs = qoCreateShaderModuleGLSL(t_device, FRAGMENT,
        layout(location = 0) in vec4 v_color;
        layout(location = 1) in float v_check;

        layout(location = 0) out vec4 f_color;

        void main()
        {
            if (v_check != 22)
                f_color = vec4(1, 0, 0, 1);
            else
                f_color = v_color;
        }
    );

    const int width = 128;
    const int height = 128;

    VkDescriptorSetLayout set_layout = qoCreateDescriptorSetLayout(t_device,
        .bindingCount = 1,
        .pBindings = (VkDescriptorSetLayoutBinding[]) {
            {
                .binding = 0,
                .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .descriptorCount = 1,
                .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
                .pImmutableSamplers = NULL,
            },
        });

    VkPipelineLayout layout = qoCreatePipelineLayout(t_device,
        .setLayoutCount = 1,
        .pSetLayouts = &set_layout);

    static const struct {
        float vertices[12][4];
        float colors[12][4];
    } vertex_data = {
        .vertices = {
            {    0, -0.5, 0, 1 },
            {  0.5,  0.0, 0, 1 },
            {    0,  0.0, 0, 1 },

            {    0, -0.5, 0, 1 },
            {    0,  0.0, 0, 1 },
            { -0.5,  0.0, 0, 1 },

            {    0,  0.5, 0, 1 },
            {    0,  0.0, 0, 1 },
            {  0.5,  0.0, 0, 1 },

            {    0,  0.5, 0, 1 },
            {    0,  0.0, 0, 1 },
            { -0.5,  0.0, 0, 1 },
        },
        .colors = {
            { 1, 1, 1, 1 },
            { 1, 1, 1, 1 },
            { 1, 1, 1, 1 },

            { 0, 1, 0, 1 },
            { 0, 1, 0, 1 },
            { 0, 1, 0, 1 },

            { 0, 0, 1, 1 },
            { 0, 0, 1, 1 },
            { 0, 0, 1, 1 },

            { 1, 0, 1, 1 },
            { 1, 0, 1, 1 },
            { 1, 0, 1, 1 },
        },
    };

    VkPipelineVertexInputStateCreateInfo vi_info = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = 2,
        .pVertexBindingDescriptions = (VkVertexInputBindingDescription[]) {
            {
                .binding = 0,
                .stride = sizeof(vertex_data.vertices[0]),
                .inputRate = VK_VERTEX_INPUT_RATE_VERTEX,
            },
            {
                .binding = 1,
                .stride = sizeof(vertex_data.colors[0]),
                .inputRate = VK_VERTEX_INPUT_RATE_VERTEX,
            },
        },

        .vertexAttributeDescriptionCount = 2,
        .pVertexAttributeDescriptions = (VkVertexInputAttributeDescription[]) {
            {
                .location = 0,
                .binding = 0,
                .format = VK_FORMAT_R32G32B32A32_SFLOAT,
                .offset = 0,
            },
            {
                .location = 1,
                .binding = 1,
                .format = VK_FORMAT_R32G32B32A32_SFLOAT,
                .offset = 0,
            },
        },
    };

    VkPipeline pipeline = qoCreateGraphicsPipeline(t_device, t_pipeline_cache,
        &(QoExtraGraphicsPipelineCreateInfo) {
            QO_EXTRA_GRAPHICS_PIPELINE_CREATE_INFO_DEFAULTS,
            .vertexShader = vs,
            .fragmentShader = fs,
            .pNext =
        &(VkGraphicsPipelineCreateInfo) {
            .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
            .pInputAssemblyState = &(VkPipelineInputAssemblyStateCreateInfo) {
                QO_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO_DEFAULTS,
                .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
            },
            .pViewportState = &(VkPipelineViewportStateCreateInfo) {
                .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
                .viewportCount = 1,
                .pViewports = &(VkViewport) { 0, 0, width, height, 0, 1 },
                .scissorCount = 1,
                .pScissors = &(VkRect2D) { { 0, 0 }, { width, height } },
            },
            .pVertexInputState = &vi_info,
            .renderPass = pass,
            .layout = layout,
            .subpass = 0,
        }});

    VkImage image = qoCreateImage(t_device,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
        .mipLevels = 1,
        .arrayLayers = params->view_count,
        .extent = {
            .width = width,
            .height = height,
            .depth = 1,
        });

    VkDeviceMemory image_mem = qoAllocImageMemory(t_device, image);
    qoBindImageMemory(t_device, image, image_mem, 0);

    VkImageView image_view = qoCreateImageView(t_device,
        QO_IMAGE_VIEW_CREATE_INFO_DEFAULTS,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .image = image,
        .viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY,
        .subresourceRange.layerCount = params->view_count);

    VkBuffer vertex_buffer = qoCreateBuffer(t_device,
        .size = sizeof(vertex_data),
        .usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);

    VkDeviceMemory vertex_mem = qoAllocBufferMemory(t_device, vertex_buffer,
        .properties = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);

    void *vertex_map = qoMapMemory(t_device, vertex_mem, 0, sizeof(vertex_data), 0);
    qoBindBufferMemory(t_device, vertex_buffer, vertex_mem, 0);
    memcpy(vertex_map, &vertex_data, sizeof(vertex_data));

    VkFramebuffer framebuffer = qoCreateFramebuffer(t_device,
        .renderPass = pass,
        .width = width,
        .height = height,
        .layers = 1,
        .attachmentCount = 1,
        .pAttachments = &image_view);

    vkCmdBeginRenderPass(t_cmd_buffer,
        &(VkRenderPassBeginInfo) {
            .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
            .renderPass = pass,
            .framebuffer = framebuffer,
            .renderArea = { { 0, 0 }, { width, height } },
            .clearValueCount = 1,
            .pClearValues = &(VkClearValue) { .color = { .float32 = {0.0, 0.0, 0.0, 1.0} } },
        }, VK_SUBPASS_CONTENTS_INLINE);

    vkCmdBindVertexBuffers(t_cmd_buffer, 0, 2,
                           (VkBuffer[]) { vertex_buffer, vertex_buffer },
                           (VkDeviceSize[]) { 0, sizeof(vertex_data.vertices) });

    vkCmdBindPipeline(t_cmd_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    vkCmdDraw(t_cmd_buffer, 12, 1, 0, 0);
    vkCmdEndRenderPass(t_cmd_buffer);

    qoEndCommandBuffer(t_cmd_buffer);
    qoQueueSubmit(t_queue, 1, &t_cmd_buffer, VK_NULL_HANDLE);
    qoQueueWaitIdle(t_queue);

    test_result_t result = TEST_RESULT_PASS;

    for (int i = 0; i < params->view_count; i++) {
        string_t ref_name = STRING_INIT;
        if ((params->view_mask & (1 << i)) == 0)
            string_printf(&ref_name, "func.multiview.ref.empty.png");
        else
            string_printf(&ref_name, "func.multiview.ref.%d.png", i);
        cru_image_t *ref = t_new_cru_image_from_filename(string_data(&ref_name));
        string_finish(&ref_name);

        cru_image_t *actual = t_new_cru_image_from_vk_image(t_device,
            t_queue, image, VK_FORMAT_R8G8B8A8_UNORM,
            VK_IMAGE_ASPECT_COLOR_BIT, width, height,
            /*miplevel*/ 0, /*array_slice*/i);

        t_dump_image_f(actual, "actual.%d.png", i);

        if (!cru_image_compare(actual, ref)) {
            loge("actual and reference images for view %d differ", i);
            result = TEST_RESULT_FAIL;

            string_t actual_name = STRING_INIT;
            string_printf(&actual_name, "%s.actual.%d.png", t_name, i);
            cru_image_write_file(actual, string_data(&actual_name));
            string_finish(&actual_name);
        }
    }

    t_end(result);
}

test_define {
    .name = "func.multiview.count_2",
    .features = {
        .multiview = true,
    },
    .start = test_multiview,
    .no_image = true,
    .user_data = &(struct params) {
        .view_count = 2,
        .view_mask = (1 << 2) - 1,
    }
};

test_define {
    .name = "func.multiview.count_2.masked_0",
    .features = {
        .multiview = true,
    },
    .start = test_multiview,
    .no_image = true,
    .user_data = &(struct params) {
        .view_count = 2,
        .view_mask = (1 << 0),
    }
};

test_define {
    .name = "func.multiview.count_2.masked_1",
    .features = {
        .multiview = true,
    },
    .start = test_multiview,
    .no_image = true,
    .user_data = &(struct params) {
        .view_count = 2,
        .view_mask = (1 << 1),
    }
};

test_define {
    .name = "func.multiview.count_6",
    .features = {
        .multiview = true,
    },
    .start = test_multiview,
    .no_image = true,
    .user_data = &(struct params) {
        .view_count = 6,
        .view_mask = (1 << 6) - 1,
    }
};

test_define {
    .name = "func.multiview.count_6.masked_0_2",
    .features = {
        .multiview = true,
    },
    .start = test_multiview,
    .no_image = true,
    .user_data = &(struct params) {
        .view_count = 6,
        .view_mask = (1 << 0) | (1 << 2),
    }
};

test_define {
    .name = "func.multiview.count_6.masked_1_3_5",
    .features = {
        .multiview = true,
    },
    .start = test_multiview,
    .no_image = true,
    .user_data = &(struct params) {
        .view_count = 6,
        .view_mask = (1 << 1) | (1 << 3) | (1 << 5),
    }
};

test_define {
    .name = "func.multiview.count_6.masked_3_4",
    .features = {
        .multiview = true,
    },
    .start = test_multiview,
    .no_image = true,
    .user_data = &(struct params) {
        .view_count = 6,
        .view_mask = (1 << 3) | (1 << 4),
    }
};

static void
test_many_inputs_clipdistance(void)
{
    if (t_physical_dev_props->limits.maxVertexInputAttributes < 20)
        t_skipf("requires at least 20 vertex input attributes");

    const unsigned width = 64;
    const unsigned height = 64;
    const unsigned view_count = 2;
    const uint32_t view_mask = (1 << view_count) - 1;
    const VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;

    VkRenderPass pass = qoCreateRenderPass(t_device,
        .pNext = &(VkRenderPassMultiviewCreateInfo) {
            .sType = VK_STRUCTURE_TYPE_RENDER_PASS_MULTIVIEW_CREATE_INFO,
            .subpassCount = 1,
            .pViewMasks = &view_mask,
        },
        .attachmentCount = 1,
        .pAttachments = (VkAttachmentDescription[]) {
            {
                QO_ATTACHMENT_DESCRIPTION_DEFAULTS,
                .format = format,
                .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
                .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
            },
        },
        .subpassCount = 1,
        .pSubpasses = (VkSubpassDescription[]) {
            {
                QO_SUBPASS_DESCRIPTION_DEFAULTS,
                .colorAttachmentCount = 1,
                .pColorAttachments = (VkAttachmentReference[]) {
                    {
                        .attachment = 0,
                        .layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    },
                },
            },
        });

    VkShaderModule vs = qoCreateShaderModuleGLSL(t_device, VERTEX,
        QO_EXTENSION GL_EXT_multiview : enable

        layout(location = 0) in uint a[20];
        flat layout(location = 0) out uint v[20];

        out gl_PerVertex {
            vec4 gl_Position;
            float gl_ClipDistance[8];
        };

        void main()
        {
            vec2 pos[3] = vec2[](
                vec2(-1.0, -1.0),
                vec2( 3.0, -1.0),
                vec2(-1.0,  3.0)
            );

            gl_Position = vec4(pos[gl_VertexIndex] +
                               vec2(float(gl_ViewIndex) * 0.001, 0.0),
                               0.0, 1.0);

            for (int i = 0; i < 8; i++)
                gl_ClipDistance[i] = 1.0;

            for (int i = 0; i < 20; i++)
                v[i] = a[i];
        }
    );

    VkShaderModule fs = qoCreateShaderModuleGLSL(t_device, FRAGMENT,
        flat layout(location = 0) in uint v[20];

        layout(location = 0) out vec4 f_color;

        void main()
        {
            const int input_count = 20;

            float clip_error = abs(gl_ClipDistance[0] - 1.0) +
                               abs(gl_ClipDistance[4] - 1.0);
            bool clip_ok = clip_error < 0.001;

            uint error = 0u;
            for (int i = 0; i < input_count; i++) {
                if (v[i] != uint(i))
                    error++;
            }

            f_color = clip_ok && error == 0u ? vec4(0.0, 1.0, 0.0, 1.0)
                                             : vec4(1.0, 0.0, 0.0, 1.0);
        }
    );

    static const uint32_t vertex_data[3][20] = {
        {  0,  1,  2,  3,  4,
           5,  6,  7,  8,  9,
          10, 11, 12, 13, 14,
          15, 16, 17, 18, 19 },
        {  0,  1,  2,  3,  4,
           5,  6,  7,  8,  9,
          10, 11, 12, 13, 14,
          15, 16, 17, 18, 19 },
        {  0,  1,  2,  3,  4,
           5,  6,  7,  8,  9,
          10, 11, 12, 13, 14,
          15, 16, 17, 18, 19 },
    };

    VkBuffer vertex_buffer = qoCreateBuffer(t_device,
        .size = sizeof(vertex_data),
        .usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);

    VkDeviceMemory vertex_mem = qoAllocBufferMemory(t_device, vertex_buffer,
        .properties = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);

    void *vertex_map = qoMapMemory(t_device, vertex_mem, 0,
                                   sizeof(vertex_data), 0);
    qoBindBufferMemory(t_device, vertex_buffer, vertex_mem, 0);
    memcpy(vertex_map, vertex_data, sizeof(vertex_data));

    VkPipelineLayout pipeline_layout = qoCreatePipelineLayout(t_device);

    VkVertexInputAttributeDescription attrs[20];
    for (uint32_t i = 0; i < ARRAY_LENGTH(attrs); i++) {
        attrs[i] = (VkVertexInputAttributeDescription) {
            .location = i,
            .binding = 0,
            .format = VK_FORMAT_R32_UINT,
            .offset = i * sizeof(uint32_t),
        };
    }

    VkPipelineVertexInputStateCreateInfo vi_info = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = 1,
        .pVertexBindingDescriptions = &(VkVertexInputBindingDescription) {
            .binding = 0,
            .stride = sizeof(vertex_data[0]),
            .inputRate = VK_VERTEX_INPUT_RATE_VERTEX,
        },
        .vertexAttributeDescriptionCount = ARRAY_LENGTH(attrs),
        .pVertexAttributeDescriptions = attrs,
    };

    VkPipeline pipeline = qoCreateGraphicsPipeline(t_device, t_pipeline_cache,
        &(QoExtraGraphicsPipelineCreateInfo) {
            QO_EXTRA_GRAPHICS_PIPELINE_CREATE_INFO_DEFAULTS,
            .vertexShader = vs,
            .fragmentShader = fs,
            .pNext =
        &(VkGraphicsPipelineCreateInfo) {
            .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
            .pInputAssemblyState = &(VkPipelineInputAssemblyStateCreateInfo) {
                QO_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO_DEFAULTS,
                .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
            },
            .pViewportState = &(VkPipelineViewportStateCreateInfo) {
                .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
                .viewportCount = 1,
                .pViewports = &(VkViewport) { 0, 0, width, height, 0, 1 },
                .scissorCount = 1,
                .pScissors = &(VkRect2D) { { 0, 0 }, { width, height } },
            },
            .pVertexInputState = &vi_info,
            .renderPass = pass,
            .layout = pipeline_layout,
            .subpass = 0,
        }});

    VkImage image = qoCreateImage(t_device,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = format,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
        .mipLevels = 1,
        .arrayLayers = view_count,
        .extent = {
            .width = width,
            .height = height,
            .depth = 1,
        });

    VkDeviceMemory image_mem = qoAllocImageMemory(t_device, image);
    qoBindImageMemory(t_device, image, image_mem, 0);

    VkImageView image_view = qoCreateImageView(t_device,
        QO_IMAGE_VIEW_CREATE_INFO_DEFAULTS,
        .format = format,
        .image = image,
        .viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY,
        .subresourceRange.layerCount = view_count);

    VkFramebuffer framebuffer = qoCreateFramebuffer(t_device,
        .renderPass = pass,
        .width = width,
        .height = height,
        .layers = 1,
        .attachmentCount = 1,
        .pAttachments = &image_view);

    vkCmdBeginRenderPass(t_cmd_buffer,
        &(VkRenderPassBeginInfo) {
            .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
            .renderPass = pass,
            .framebuffer = framebuffer,
            .renderArea = { { 0, 0 }, { width, height } },
            .clearValueCount = 1,
            .pClearValues = &(VkClearValue) {
                .color = { .float32 = { 0.0, 0.0, 0.0, 1.0 } },
            },
        }, VK_SUBPASS_CONTENTS_INLINE);

    vkCmdBindVertexBuffers(t_cmd_buffer, 0, 1,
                           &(VkBuffer) { vertex_buffer },
                           &(VkDeviceSize) { 0 });

    vkCmdBindPipeline(t_cmd_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    vkCmdDraw(t_cmd_buffer, 3, 1, 0, 0);
    vkCmdEndRenderPass(t_cmd_buffer);

    qoEndCommandBuffer(t_cmd_buffer);
    qoQueueSubmit(t_queue, 1, &t_cmd_buffer, VK_NULL_HANDLE);
    qoQueueWaitIdle(t_queue);

    cru_image_t *ref = t_new_cru_image_from_filename("64x64-green.ref.png");

    test_result_t result = TEST_RESULT_PASS;

    for (unsigned i = 0; i < view_count; i++) {
        cru_image_t *actual = t_new_cru_image_from_vk_image(t_device,
            t_queue, image, format, VK_IMAGE_ASPECT_COLOR_BIT, width, height,
            /* miplevel */ 0, /* array_slice */ i);

        t_dump_image_f(actual, "actual.%d.png", i);

        if (!cru_image_compare(actual, ref)) {
            loge("actual and reference images for view %d differ", i);
            result = TEST_RESULT_FAIL;
        }
    }

    t_end(result);
}

test_define {
    .name = "func.multiview.many_inputs.clipdistance",
    .features = {
        .multiview = true,
        .shaderClipDistance = true,
    },
    .start = test_many_inputs_clipdistance,
    .no_image = true,
    .api_version = VK_MAKE_VERSION(1, 1, 0),
};

static void
test_many_inputs_view_dependent_output(void)
{
    if (t_physical_dev_props->limits.maxVertexInputAttributes < 20)
        t_skipf("requires at least 20 vertex input attributes");

    const unsigned width = 64;
    const unsigned height = 64;
    const unsigned view_count = 2;
    const uint32_t view_mask = (1 << view_count) - 1;
    const VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;

    VkRenderPass pass = qoCreateRenderPass(t_device,
        .pNext = &(VkRenderPassMultiviewCreateInfo) {
            .sType = VK_STRUCTURE_TYPE_RENDER_PASS_MULTIVIEW_CREATE_INFO,
            .subpassCount = 1,
            .pViewMasks = &view_mask,
        },
        .attachmentCount = 1,
        .pAttachments = (VkAttachmentDescription[]) {
            {
                QO_ATTACHMENT_DESCRIPTION_DEFAULTS,
                .format = format,
                .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
                .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
            },
        },
        .subpassCount = 1,
        .pSubpasses = (VkSubpassDescription[]) {
            {
                QO_SUBPASS_DESCRIPTION_DEFAULTS,
                .colorAttachmentCount = 1,
                .pColorAttachments = (VkAttachmentReference[]) {
                    {
                        .attachment = 0,
                        .layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    },
                },
            },
        });

    VkShaderModule vs = qoCreateShaderModuleGLSL(t_device, VERTEX,
        QO_EXTENSION GL_EXT_multiview : enable

        layout(location = 0) in uint a[20];
        flat layout(location = 0) out uint v[20];

        void main()
        {
            vec2 pos[3] = vec2[](
                vec2(-1.0, -1.0),
                vec2( 3.0, -1.0),
                vec2(-1.0,  3.0)
            );

            gl_Position = vec4(pos[gl_VertexIndex], 0.0, 1.0);

            for (int i = 0; i < 20; i++)
                v[i] = a[i];

            v[19] += uint(gl_ViewIndex);
        }
    );

    VkShaderModule fs = qoCreateShaderModuleGLSL(t_device, FRAGMENT,
        QO_EXTENSION GL_EXT_multiview : enable

        flat layout(location = 0) in uint v[20];

        layout(location = 0) out vec4 f_color;

        void main()
        {
            const int input_count = 20;
            uint view_delta = uint(gl_ViewIndex);

            uint error = 0u;
            for (int i = 0; i < input_count; i++) {
                uint expected = uint(i);
                if (i == input_count - 1)
                    expected += view_delta;
                if (v[i] != expected)
                    error++;
            }

            f_color = error == 0u ? vec4(0.0, 1.0, 0.0, 1.0)
                                  : vec4(1.0, 0.0, 0.0, 1.0);
        }
    );

    static const uint32_t vertex_data[3][20] = {
        {  0,  1,  2,  3,  4,
           5,  6,  7,  8,  9,
          10, 11, 12, 13, 14,
          15, 16, 17, 18, 19 },
        {  0,  1,  2,  3,  4,
           5,  6,  7,  8,  9,
          10, 11, 12, 13, 14,
          15, 16, 17, 18, 19 },
        {  0,  1,  2,  3,  4,
           5,  6,  7,  8,  9,
          10, 11, 12, 13, 14,
          15, 16, 17, 18, 19 },
    };

    VkBuffer vertex_buffer = qoCreateBuffer(t_device,
        .size = sizeof(vertex_data),
        .usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);

    VkDeviceMemory vertex_mem = qoAllocBufferMemory(t_device, vertex_buffer,
        .properties = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);

    void *vertex_map = qoMapMemory(t_device, vertex_mem, 0,
                                   sizeof(vertex_data), 0);
    qoBindBufferMemory(t_device, vertex_buffer, vertex_mem, 0);
    memcpy(vertex_map, vertex_data, sizeof(vertex_data));

    VkPipelineLayout pipeline_layout = qoCreatePipelineLayout(t_device);

    VkVertexInputAttributeDescription attrs[20];
    for (uint32_t i = 0; i < ARRAY_LENGTH(attrs); i++) {
        attrs[i] = (VkVertexInputAttributeDescription) {
            .location = i,
            .binding = 0,
            .format = VK_FORMAT_R32_UINT,
            .offset = i * sizeof(uint32_t),
        };
    }

    VkPipelineVertexInputStateCreateInfo vi_info = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = 1,
        .pVertexBindingDescriptions = &(VkVertexInputBindingDescription) {
            .binding = 0,
            .stride = sizeof(vertex_data[0]),
            .inputRate = VK_VERTEX_INPUT_RATE_VERTEX,
        },
        .vertexAttributeDescriptionCount = ARRAY_LENGTH(attrs),
        .pVertexAttributeDescriptions = attrs,
    };

    VkPipeline pipeline = qoCreateGraphicsPipeline(t_device, t_pipeline_cache,
        &(QoExtraGraphicsPipelineCreateInfo) {
            QO_EXTRA_GRAPHICS_PIPELINE_CREATE_INFO_DEFAULTS,
            .vertexShader = vs,
            .fragmentShader = fs,
            .pNext =
        &(VkGraphicsPipelineCreateInfo) {
            .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
            .pInputAssemblyState = &(VkPipelineInputAssemblyStateCreateInfo) {
                QO_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO_DEFAULTS,
                .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
            },
            .pViewportState = &(VkPipelineViewportStateCreateInfo) {
                .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
                .viewportCount = 1,
                .pViewports = &(VkViewport) { 0, 0, width, height, 0, 1 },
                .scissorCount = 1,
                .pScissors = &(VkRect2D) { { 0, 0 }, { width, height } },
            },
            .pVertexInputState = &vi_info,
            .renderPass = pass,
            .layout = pipeline_layout,
            .subpass = 0,
        }});

    VkImage image = qoCreateImage(t_device,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = format,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
        .mipLevels = 1,
        .arrayLayers = view_count,
        .extent = {
            .width = width,
            .height = height,
            .depth = 1,
        });

    VkDeviceMemory image_mem = qoAllocImageMemory(t_device, image);
    qoBindImageMemory(t_device, image, image_mem, 0);

    VkImageView image_view = qoCreateImageView(t_device,
        QO_IMAGE_VIEW_CREATE_INFO_DEFAULTS,
        .format = format,
        .image = image,
        .viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY,
        .subresourceRange.layerCount = view_count);

    VkFramebuffer framebuffer = qoCreateFramebuffer(t_device,
        .renderPass = pass,
        .width = width,
        .height = height,
        .layers = 1,
        .attachmentCount = 1,
        .pAttachments = &image_view);

    vkCmdBeginRenderPass(t_cmd_buffer,
        &(VkRenderPassBeginInfo) {
            .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
            .renderPass = pass,
            .framebuffer = framebuffer,
            .renderArea = { { 0, 0 }, { width, height } },
            .clearValueCount = 1,
            .pClearValues = &(VkClearValue) {
                .color = { .float32 = { 0.0, 0.0, 0.0, 1.0 } },
            },
        }, VK_SUBPASS_CONTENTS_INLINE);

    vkCmdBindVertexBuffers(t_cmd_buffer, 0, 1,
                           &(VkBuffer) { vertex_buffer },
                           &(VkDeviceSize) { 0 });

    vkCmdBindPipeline(t_cmd_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    vkCmdDraw(t_cmd_buffer, 3, 1, 0, 0);
    vkCmdEndRenderPass(t_cmd_buffer);

    qoEndCommandBuffer(t_cmd_buffer);
    qoQueueSubmit(t_queue, 1, &t_cmd_buffer, VK_NULL_HANDLE);
    qoQueueWaitIdle(t_queue);

    cru_image_t *ref = t_new_cru_image_from_filename("64x64-green.ref.png");

    test_result_t result = TEST_RESULT_PASS;

    for (unsigned i = 0; i < view_count; i++) {
        cru_image_t *actual = t_new_cru_image_from_vk_image(t_device,
            t_queue, image, format, VK_IMAGE_ASPECT_COLOR_BIT, width, height,
            /* miplevel */ 0, /* array_slice */ i);

        t_dump_image_f(actual, "actual.%d.png", i);

        if (!cru_image_compare(actual, ref)) {
            loge("actual and reference images for view %d differ", i);
            result = TEST_RESULT_FAIL;
        }
    }

    t_end(result);
}

test_define {
    .name = "func.multiview.many_inputs.view_dependent_output",
    .features = {
        .multiview = true,
    },
    .start = test_many_inputs_view_dependent_output,
    .no_image = true,
    .api_version = VK_MAKE_VERSION(1, 1, 0),
};

