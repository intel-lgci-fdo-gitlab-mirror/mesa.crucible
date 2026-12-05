// Copyright 2026 Intel Corporation
// SPDX-License-Identifier: MIT

#include "tapi/t.h"

#include "src/tests/func/shader/primitive-id-spirv.h"

// Must stay in sync with the 16.0 diagonal split in the fragment shader.
#define SIZE 16

enum variant {
    VARIANT_BASIC,
    VARIANT_XFB_LEADING,
    VARIANT_XFB_TRAILING,
    VARIANT_GS,
};

struct params {
    enum variant variant;
};

static VkShaderModule
create_vertex_shader(enum variant variant)
{
    switch (variant) {
    case VARIANT_BASIC:
        return qoCreateShaderModuleGLSL(t_device, VERTEX,
            layout(location = 1) out vec4 v[16];

            void main()
            {
                const vec2 positions[6] = vec2[](
                    vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(-1.0, 1.0),
                    vec2( 1.0, -1.0), vec2(1.0,  1.0), vec2(-1.0, 1.0)
                );
                gl_Position = vec4(positions[gl_VertexIndex], 0.0, 1.0);

                uint prim = uint(gl_VertexIndex) / 3u;
                for (int i = 0; i < 16; i++) {
                    float base = float(prim * 64u + uint(i) * 4u);
                    v[i] = vec4(base + 1.0, base + 2.0, base + 3.0, base + 4.0);
                }
            }
        );

    // Use XFB qualifiers so the unused output stays in the VS output layout
    // without running transform feedback.
    case VARIANT_XFB_LEADING:
        return qoCreateShaderModuleGLSL(t_device, VERTEX,
            layout(location = 0, xfb_buffer = 0, xfb_offset = 0) out vec4 extra;
            layout(location = 1) out vec4 v[16];

            void main()
            {
                const vec2 positions[6] = vec2[](
                    vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(-1.0, 1.0),
                    vec2( 1.0, -1.0), vec2(1.0,  1.0), vec2(-1.0, 1.0)
                );
                gl_Position = vec4(positions[gl_VertexIndex], 0.0, 1.0);
                extra = vec4(float(gl_VertexIndex) + 1000.0);

                uint prim = uint(gl_VertexIndex) / 3u;
                for (int i = 0; i < 16; i++) {
                    float base = float(prim * 64u + uint(i) * 4u);
                    v[i] = vec4(base + 1.0, base + 2.0, base + 3.0, base + 4.0);
                }
            }
        );

    case VARIANT_XFB_TRAILING:
        return qoCreateShaderModuleGLSL(t_device, VERTEX,
            layout(location = 1) out vec4 v[16];
            layout(location = 17, xfb_buffer = 0, xfb_offset = 0) out vec4 extra;

            void main()
            {
                const vec2 positions[6] = vec2[](
                    vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(-1.0, 1.0),
                    vec2( 1.0, -1.0), vec2(1.0,  1.0), vec2(-1.0, 1.0)
                );
                gl_Position = vec4(positions[gl_VertexIndex], 0.0, 1.0);
                extra = vec4(float(gl_VertexIndex) + 1000.0);

                uint prim = uint(gl_VertexIndex) / 3u;
                for (int i = 0; i < 16; i++) {
                    float base = float(prim * 64u + uint(i) * 4u);
                    v[i] = vec4(base + 1.0, base + 2.0, base + 3.0, base + 4.0);
                }
            }
        );

    case VARIANT_GS:
        return qoCreateShaderModuleGLSL(t_device, VERTEX,
            void main()
            {
                const vec2 positions[6] = vec2[](
                    vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(-1.0, 1.0),
                    vec2( 1.0, -1.0), vec2(1.0,  1.0), vec2(-1.0, 1.0)
                );
                gl_Position = vec4(positions[gl_VertexIndex], 0.0, 1.0);
            }
        );
    }

    t_failf("unexpected variant %d", variant);
}

static void
start(void)
{
    const struct params *p = t_user_data;
    const VkPhysicalDeviceLimits *limits = &t_physical_dev_props->limits;
    if (limits->maxVertexOutputComponents < 76 ||
        limits->maxFragmentInputComponents < 76 ||
        (p->variant == VARIANT_GS && limits->maxGeometryOutputComponents < 76))
        t_skipf("requires at least 76 inter-stage shader components");

    VkShaderModule vs = create_vertex_shader(p->variant);
    VkShaderModule gs = VK_NULL_HANDLE;
    if (p->variant == VARIANT_GS) {
        gs = qoCreateShaderModuleGLSL(t_device, GEOMETRY,
            layout(triangles) in;
            layout(triangle_strip, max_vertices = 3) out;
            layout(location = 1) out vec4 v[16];

            void main()
            {
                uint prim = uint(gl_PrimitiveIDIn);
                for (int vert = 0; vert < 3; vert++) {
                    gl_Position = gl_in[vert].gl_Position;
                    gl_PrimitiveID = gl_PrimitiveIDIn + 7;
                    for (int i = 0; i < 16; i++) {
                        float base = float(prim * 64u + uint(i) * 4u);
                        v[i] = vec4(base + 1.0, base + 2.0,
                                    base + 3.0, base + 4.0);
                    }
                    EmitVertex();
                }
                EndPrimitive();
            }
        );
    }

    VkShaderModule fs = qoCreateShaderModuleGLSL(t_device, FRAGMENT,
        layout(location = 1) in vec4 v[16];
        layout(location = 0) out uvec4 out_data;

        void main()
        {
            uint expected_prim =
                (gl_FragCoord.x + gl_FragCoord.y < 16.0) ? 0u : 1u;
            uint mismatch_mask = 0u;
            for (int i = 0; i < 16; i++) {
                float base = float(expected_prim * 64u + uint(i) * 4u);
                vec4 expected = vec4(base + 1.0, base + 2.0,
                                     base + 3.0, base + 4.0);
                if (any(not(lessThanEqual(abs(v[i] - expected), vec4(0.01)))))
                    mismatch_mask |= 1u << uint(i);
            }
            out_data = uvec4(uint(gl_PrimitiveID), mismatch_mask, 0u, 1u);
        }
    );

    const VkFormat format = VK_FORMAT_R32G32B32A32_UINT;
    VkImage image = qoCreateImage(t_device,
        .format = format,
        .extent = { SIZE, SIZE, 1 },
        .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                 VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    VkDeviceMemory image_mem = qoAllocImageMemory(t_device, image,
        .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    qoBindImageMemory(t_device, image, image_mem, 0);
    VkImageView view = qoCreateImageView(t_device,
        .image = image,
        .format = format,
        .subresourceRange = {
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .levelCount = 1,
            .layerCount = 1,
        });

    VkBuffer readback = qoCreateBuffer(t_device,
        .size = SIZE * SIZE * 4 * sizeof(uint32_t),
        .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    VkDeviceMemory readback_mem = qoAllocBufferMemory(t_device, readback,
        .properties = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                      VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    qoBindBufferMemory(t_device, readback, readback_mem, 0);

    VkRenderPass render_pass = qoCreateRenderPass(t_device,
        .attachmentCount = 1,
        .pAttachments = &(VkAttachmentDescription) {
            .format = format,
            .samples = VK_SAMPLE_COUNT_1_BIT,
            .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
            .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
            .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
            .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
            .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            .finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        },
        .subpassCount = 1,
        .pSubpasses = &(VkSubpassDescription) {
            .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
            .colorAttachmentCount = 1,
            .pColorAttachments = &(VkAttachmentReference) {
                .attachment = 0,
                .layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            },
        },
        .dependencyCount = 1,
        .pDependencies = &(VkSubpassDependency) {
            .srcSubpass = 0,
            .dstSubpass = VK_SUBPASS_EXTERNAL,
            .srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            .dstStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT,
            .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
        });
    VkFramebuffer framebuffer = qoCreateFramebuffer(t_device,
        .renderPass = render_pass,
        .width = SIZE, .height = SIZE, .layers = 1,
        .attachmentCount = 1,
        .pAttachments = &view);

    VkPipelineLayout layout = qoCreatePipelineLayout(t_device);
    VkPipeline pipeline = qoCreateGraphicsPipeline(t_device, t_pipeline_cache,
        &(QoExtraGraphicsPipelineCreateInfo) {
            QO_EXTRA_GRAPHICS_PIPELINE_CREATE_INFO_DEFAULTS,
            .vertexShader = vs,
            .geometryShader = gs,
            .fragmentShader = fs,
            .pNext = &(VkGraphicsPipelineCreateInfo) {
                .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
                .pVertexInputState = &(VkPipelineVertexInputStateCreateInfo) {
                    .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
                },
                .pViewportState = &(VkPipelineViewportStateCreateInfo) {
                    .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
                    .viewportCount = 1,
                    .pViewports = &(VkViewport) { 0, 0, SIZE, SIZE, 0, 1 },
                    .scissorCount = 1,
                    .pScissors = &(VkRect2D) { { 0, 0 }, { SIZE, SIZE } },
                },
                .layout = layout,
                .renderPass = render_pass,
                .subpass = 0,
            },
        });

    vkCmdBeginRenderPass(t_cmd_buffer, &(VkRenderPassBeginInfo) {
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
        .renderPass = render_pass,
        .framebuffer = framebuffer,
        .renderArea = { { 0, 0 }, { SIZE, SIZE } },
        .clearValueCount = 1,
        .pClearValues = &(VkClearValue) {
            .color.uint32 = { UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX },
        },
    }, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(t_cmd_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    vkCmdDraw(t_cmd_buffer, 6, 1, 0, 0);
    vkCmdEndRenderPass(t_cmd_buffer);

    vkCmdCopyImageToBuffer(t_cmd_buffer, image,
        VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback, 1,
        &(VkBufferImageCopy) {
            .imageSubresource = {
                .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                .layerCount = 1,
            },
            .imageExtent = { SIZE, SIZE, 1 },
        });
    vkCmdPipelineBarrier(t_cmd_buffer,
        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
        0, 1, &(VkMemoryBarrier) {
            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
        }, 0, NULL, 0, NULL);

    qoEndCommandBuffer(t_cmd_buffer);
    qoQueueSubmit(t_queue, 1, &t_cmd_buffer, VK_NULL_HANDLE);
    qoQueueWaitIdle(t_queue);

    const uint32_t *pixels = qoMapMemory(t_device, readback_mem, 0,
                                         VK_WHOLE_SIZE, 0);
    const uint32_t prim_id_bias = p->variant == VARIANT_GS ? 7u : 0u;

    for (unsigned y = 0; y < SIZE; y++) {
        for (unsigned x = 0; x < SIZE; x++) {
            if (x + y == SIZE - 1)
                continue;

            const uint32_t *px = &pixels[(y * SIZE + x) * 4];
            const uint32_t expected_prim = (x + y < SIZE - 1) ? 0u : 1u;

            t_assertf(px[3] == 1u,
                      "pixel (%u, %u) was not rendered (got %u)",
                      x, y, px[3]);
            t_assertf(px[0] == expected_prim + prim_id_bias,
                      "pixel (%u, %u): gl_PrimitiveID = %u, expected %u",
                      x, y, px[0], expected_prim + prim_id_bias);
            t_assertf(px[1] == 0u,
                      "pixel (%u, %u): varying mismatch mask 0x%x (prim %u)",
                      x, y, px[1], expected_prim);
        }
    }

    t_pass();
}

// Reading gl_PrimitiveID in FS requires OpCapability Geometry (geometryShader).
#define CASE(name_suffix, var, xfb) \
    test_define { \
        .name = "func.shader.primitive-id." name_suffix, \
        .start = start, \
        .user_data = &(const struct params) { var }, \
        .no_image = true, \
        .queue_setup = QUEUE_SETUP_GRAPHICS, \
        .api_version = VK_API_VERSION_1_1, \
        .features = { \
            .geometryShader = true, \
            .transformFeedback = xfb, \
        }, \
    }

CASE("many-inputs", VARIANT_BASIC, false);
CASE("many-inputs-xfb", VARIANT_XFB_LEADING, true);
CASE("many-inputs-xfb-trailing", VARIANT_XFB_TRAILING, true);
CASE("many-inputs-gs", VARIANT_GS, false);
