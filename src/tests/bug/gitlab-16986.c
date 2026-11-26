// Copyright 2026 Intel Corporation
// SPDX-License-Identifier: MIT

#include "tapi/t.h"
#include "util/misc.h"

#include "src/tests/bug/gitlab-16986-spirv.h"

/* This is a test for issues raised in
 * https://gitlab.freedesktop.org/mesa/mesa/-/issues/16986
 *
 * The issue is related to switches between different binding model
 * and the driver not correctly emitting the data the shaders use for
 * the resource accesses.
 */

#define GET_DEVICE_FUNCTION_PTR(name) \
    PFN_##name name = (PFN_##name)vkGetDeviceProcAddr(t_device, #name); \
    t_assert(name != NULL);

enum other_mode {
    OTHER_MODE_LEGACY,
    OTHER_MODE_HEAP,
};

struct params {
    enum other_mode other_mode;
    bool graphics_flush;
};

#define NUM_RESULTS 3

static const uint32_t expected[NUM_RESULTS] = {
    0x11111111, 0x22222222, 0x33333333,
};

struct push {
    uint32_t idx;
    uint32_t val;
};

static VkDeviceAddress
get_buffer_address(VkBuffer buffer)
{
    GET_DEVICE_FUNCTION_PTR(vkGetBufferDeviceAddressKHR);
    return vkGetBufferDeviceAddressKHR(t_device,
        &(VkBufferDeviceAddressInfo) {
            .sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO,
            .buffer = buffer,
        });
}

static VkBuffer
create_bda_buffer(VkDeviceSize size, VkBufferUsageFlags usage,
                  VkDeviceMemory *out_mem)
{
    VkBuffer buffer = qoCreateBuffer(t_device,
        .size = size,
        .usage = usage | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT);
    VkDeviceMemory mem = qoAllocBufferMemory(t_device, buffer,
        .properties = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                      VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
        .pNext = &(VkMemoryAllocateFlagsInfo) {
            .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO,
            .flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT,
        });
    qoBindBufferMemory(t_device, buffer, mem, 0);
    *out_mem = mem;
    return buffer;
}

static VkPipeline
create_compute_pipeline(VkShaderModule cs, VkPipelineLayout layout,
                        VkPipelineCreateFlags2 flags,
                        const void *stage_pnext)
{
    VkPipeline pipeline;
    VkResult result = vkCreateComputePipelines(t_device, t_pipeline_cache, 1,
        &(VkComputePipelineCreateInfo) {
            .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
            .pNext = &(VkPipelineCreateFlags2CreateInfo) {
                .sType = VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO,
                .flags = flags,
            },
            .stage = {
                .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                .pNext = stage_pnext,
                .stage = VK_SHADER_STAGE_COMPUTE_BIT,
                .module = cs,
                .pName = "main",
            },
            .layout = layout,
        }, NULL, &pipeline);
    t_assert(result == VK_SUCCESS);
    t_cleanup_push_vk_pipeline(t_device, pipeline);
    return pipeline;
}

static void
compute_barrier(VkCommandBuffer cmd)
{
    vkCmdPipelineBarrier(cmd,
                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         0, 1,
                         &(VkMemoryBarrier) {
                             .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                             .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
                             .dstAccessMask = VK_ACCESS_SHADER_READ_BIT |
                                              VK_ACCESS_SHADER_WRITE_BIT,
                         }, 0, NULL, 0, NULL);
}

/* A descriptor buffer holding one set of a layout whose binding 0 is a
 * storage buffer (pointing at [ssbo_addr, ssbo_addr + ssbo_size)). The set is
 * placed at a non-zero offset to make the offset values more distinctive.
 */
struct db {
    VkDeviceAddress addr;
    VkDeviceSize set_offset;
};

static void
create_db(struct db *db, VkDescriptorSetLayout set_layout,
          VkDeviceAddress ssbo_addr, VkDeviceSize ssbo_size)
{
    GET_DEVICE_FUNCTION_PTR(vkGetDescriptorSetLayoutSizeEXT);
    GET_DEVICE_FUNCTION_PTR(vkGetDescriptorSetLayoutBindingOffsetEXT);
    GET_DEVICE_FUNCTION_PTR(vkGetDescriptorEXT);

    VkPhysicalDeviceDescriptorBufferPropertiesEXT db_props = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_BUFFER_PROPERTIES_EXT,
    };
    vkGetPhysicalDeviceProperties2(t_physical_dev,
        &(VkPhysicalDeviceProperties2) {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,
            .pNext = &db_props,
        });

    VkDeviceSize set_size;
    vkGetDescriptorSetLayoutSizeEXT(t_device, set_layout, &set_size);
    VkDeviceSize binding_offset;
    vkGetDescriptorSetLayoutBindingOffsetEXT(t_device, set_layout, 0,
                                             &binding_offset);

    db->set_offset =
        cru_align_size(256, db_props.descriptorBufferOffsetAlignment);
    const VkDeviceSize size = db->set_offset + set_size;

    VkDeviceMemory mem;
    VkBuffer buffer =
        create_bda_buffer(size,
                          VK_BUFFER_USAGE_RESOURCE_DESCRIPTOR_BUFFER_BIT_EXT |
                          VK_BUFFER_USAGE_SAMPLER_DESCRIPTOR_BUFFER_BIT_EXT,
                          &mem);
    uint8_t *map = qoMapMemory(t_device, mem, 0, size, 0);
    memset(map, 0, size);
    vkGetDescriptorEXT(t_device,
        &(VkDescriptorGetInfoEXT) {
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_GET_INFO_EXT,
            .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .data.pStorageBuffer = &(VkDescriptorAddressInfoEXT) {
                .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_ADDRESS_INFO_EXT,
                .address = ssbo_addr,
                .range = ssbo_size,
                .format = VK_FORMAT_UNDEFINED,
            },
        },
        db_props.storageBufferDescriptorSize,
        map + db->set_offset + binding_offset);
    db->addr = get_buffer_address(buffer);
}

static VkPhysicalDeviceDescriptorHeapPropertiesEXT
get_heap_props(void)
{
    VkPhysicalDeviceDescriptorHeapPropertiesEXT heap_props = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_HEAP_PROPERTIES_EXT,
    };
    vkGetPhysicalDeviceProperties2(t_physical_dev,
        &(VkPhysicalDeviceProperties2) {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,
            .pNext = &heap_props,
        });
    return heap_props;
}

/* A resource heap holding a single storage buffer descriptor (pointing at
 * [ssbo_addr, ssbo_addr + ssbo_size)) at a non-zero offset, followed by the
 * reserved range. The bytes at offset 0 are left zeroed, so a shader reading
 * the heap with a bogus (zero) base offset doesn't find a valid descriptor.
 */
struct heap {
    VkBindHeapInfoEXT bind_info;
    VkDescriptorSetAndBindingMappingEXT mapping;
    VkShaderDescriptorSetAndBindingMappingInfoEXT mapping_info;
};

static void
create_heap(struct heap *heap, VkDeviceAddress ssbo_addr, VkDeviceSize ssbo_size)
{
    GET_DEVICE_FUNCTION_PTR(vkWriteResourceDescriptorsEXT);

    const VkPhysicalDeviceDescriptorHeapPropertiesEXT heap_props =
        get_heap_props();

    const VkDeviceSize desc_offset =
        cru_align_size(4096 + 64, heap_props.bufferDescriptorAlignment);
    const VkDeviceSize reserved_offset =
        cru_align_size(desc_offset + heap_props.bufferDescriptorSize,
                       heap_props.bufferDescriptorAlignment);
    const VkDeviceSize heap_size =
        cru_align_size(reserved_offset + heap_props.minResourceHeapReservedRange,
                       4096);

    VkDeviceMemory heap_mem;
    VkBuffer heap_buffer =
        create_bda_buffer(heap_size, VK_BUFFER_USAGE_DESCRIPTOR_HEAP_BIT_EXT,
                          &heap_mem);
    uint8_t *heap_map = qoMapMemory(t_device, heap_mem, 0, heap_size, 0);
    memset(heap_map, 0, heap_size);

    VkResult result = vkWriteResourceDescriptorsEXT(t_device, 1,
        &(VkResourceDescriptorInfoEXT) {
            .sType = VK_STRUCTURE_TYPE_RESOURCE_DESCRIPTOR_INFO_EXT,
            .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .data.pAddressRange = &(VkDeviceAddressRangeEXT) {
                .address = ssbo_addr,
                .size = ssbo_size,
            },
        },
        &(VkHostAddressRangeEXT) {
            .address = heap_map + desc_offset,
            .size = heap_props.bufferDescriptorSize,
        });
    t_assert(result == VK_SUCCESS);

    const VkDeviceAddress heap_addr = get_buffer_address(heap_buffer);
    t_assert(heap_addr % heap_props.resourceHeapAlignment == 0);

    heap->bind_info = (VkBindHeapInfoEXT) {
        .sType = VK_STRUCTURE_TYPE_BIND_HEAP_INFO_EXT,
        .heapRange = {
            .address = heap_addr,
            .size = heap_size,
        },
        .reservedRangeOffset = reserved_offset,
        .reservedRangeSize = heap_props.minResourceHeapReservedRange,
    };

    /* set=0/binding=0 is mapped onto the descriptor in the heap */
    heap->mapping = (VkDescriptorSetAndBindingMappingEXT) {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_AND_BINDING_MAPPING_EXT,
        .descriptorSet = 0,
        .firstBinding = 0,
        .bindingCount = 1,
        .resourceMask = VK_SPIRV_RESOURCE_TYPE_ALL_EXT,
        .source = VK_DESCRIPTOR_MAPPING_SOURCE_HEAP_WITH_CONSTANT_OFFSET_EXT,
        .sourceData.constantOffset = {
            .heapOffset = desc_offset,
            .heapArrayStride = heap_props.bufferDescriptorSize,
        },
    };
    heap->mapping_info = (VkShaderDescriptorSetAndBindingMappingInfoEXT) {
        .sType = VK_STRUCTURE_TYPE_SHADER_DESCRIPTOR_SET_AND_BINDING_MAPPING_INFO_EXT,
        .mappingCount = 1,
        .pMappings = &heap->mapping,
    };
}

static void
test(void)
{
    const struct params *params = t_user_data;

    t_require_ext("VK_EXT_descriptor_buffer");
    t_require_ext("VK_KHR_buffer_device_address");
    t_require_ext("VK_KHR_maintenance5");
    if (params->other_mode == OTHER_MODE_HEAP)
        t_require_ext("VK_EXT_descriptor_heap");

    GET_DEVICE_FUNCTION_PTR(vkCmdBindDescriptorBuffersEXT);
    GET_DEVICE_FUNCTION_PTR(vkCmdSetDescriptorBufferOffsetsEXT);

    /* Result buffer, written by all the dispatches */
    VkDeviceMemory result_mem;
    VkBuffer result_buffer =
        create_bda_buffer(NUM_RESULTS * sizeof(uint32_t),
                          VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &result_mem);
    uint32_t *results = qoMapMemory(t_device, result_mem, 0,
                                    NUM_RESULTS * sizeof(uint32_t), 0);
    memset(results, 0, NUM_RESULTS * sizeof(uint32_t));
    const VkDeviceAddress result_addr = get_buffer_address(result_buffer);

    /* Shader used with descriptor buffers & legacy descriptor sets */
    VkShaderModule cs = qoCreateShaderModuleGLSL(t_device, COMPUTE,
        layout(local_size_x = 1) in;

        layout(set = 0, binding = 0, std430) buffer Results {
            uint v[];
        };

        layout(push_constant) uniform Push {
            uint idx;
            uint val;
        };

        void main()
        {
            v[idx] = val;
        }
    );

    const VkPushConstantRange push_range = {
        .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT,
        .offset = 0,
        .size = sizeof(struct push),
    };

    /* Descriptor buffer pipeline */
    VkDescriptorSetLayout db_set_layout = qoCreateDescriptorSetLayout(t_device,
        .flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_DESCRIPTOR_BUFFER_BIT_EXT,
        .bindingCount = 1,
        .pBindings = (VkDescriptorSetLayoutBinding[]) {
            {
                .binding = 0,
                .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .descriptorCount = 1,
                .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT |
                              VK_SHADER_STAGE_FRAGMENT_BIT,
            },
        });
    VkPipelineLayout db_layout = qoCreatePipelineLayout(t_device,
        .setLayoutCount = 1,
        .pSetLayouts = &db_set_layout,
        .pushConstantRangeCount = 1,
        .pPushConstantRanges = &push_range);
    VkPipeline db_pipeline =
        create_compute_pipeline(cs, db_layout,
                                VK_PIPELINE_CREATE_2_DESCRIPTOR_BUFFER_BIT_EXT,
                                NULL);

    struct db db;
    create_db(&db, db_set_layout, result_addr, NUM_RESULTS * sizeof(uint32_t));
    const VkDeviceAddress db_addr = db.addr;
    const VkDeviceSize db_set_offset = db.set_offset;

    /* The other binding mode's pipeline */
    VkPipeline other_pipeline;
    VkPipelineLayout legacy_layout = VK_NULL_HANDLE;
    VkDescriptorSet legacy_set = VK_NULL_HANDLE;
    struct heap heap;

    if (params->other_mode == OTHER_MODE_LEGACY) {
        VkDescriptorSetLayout legacy_set_layout =
            qoCreateDescriptorSetLayout(t_device,
                .bindingCount = 1,
                .pBindings = (VkDescriptorSetLayoutBinding[]) {
                    {
                        .binding = 0,
                        .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                        .descriptorCount = 1,
                        .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT,
                    },
                });
        legacy_layout = qoCreatePipelineLayout(t_device,
            .setLayoutCount = 1,
            .pSetLayouts = &legacy_set_layout,
            .pushConstantRangeCount = 1,
            .pPushConstantRanges = &push_range);
        other_pipeline = create_compute_pipeline(cs, legacy_layout, 0, NULL);

        legacy_set = qoAllocateDescriptorSet(t_device,
            .descriptorPool = t_descriptor_pool,
            .pSetLayouts = &legacy_set_layout);
        vkUpdateDescriptorSets(t_device, 1,
            &(VkWriteDescriptorSet) {
                .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                .dstSet = legacy_set,
                .dstBinding = 0,
                .descriptorCount = 1,
                .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .pBufferInfo = &(VkDescriptorBufferInfo) {
                    .buffer = result_buffer,
                    .offset = 0,
                    .range = VK_WHOLE_SIZE,
                },
            }, 0, NULL);
    } else {
        /* Same shader, with set=0/binding=0 mapped onto the resource heap at
         * a non-zero offset (no push constants in heap mode, the index &
         * value are constants).
         */
        VkShaderModule heap_cs = qoCreateShaderModuleGLSL(t_device, COMPUTE,
            layout(local_size_x = 1) in;

            layout(set = 0, binding = 0, std430) buffer Results {
                uint v[];
            };

            void main()
            {
                v[1] = 0x22222222u;
            }
        );

        create_heap(&heap, result_addr, NUM_RESULTS * sizeof(uint32_t));
        other_pipeline = create_compute_pipeline(
            heap_cs, VK_NULL_HANDLE,
            VK_PIPELINE_CREATE_2_DESCRIPTOR_HEAP_BIT_EXT,
            &heap.mapping_info);
    }

    /* Graphics pipeline using descriptor buffers, only used to have the
     * graphics bind point flush the BUFFER binding mode first.
     */
    VkPipeline gfx_pipeline = VK_NULL_HANDLE;
    if (params->graphics_flush) {
        VkShaderModule vs = qoCreateShaderModuleGLSL(t_device, VERTEX,
            void main()
            {
                vec2 pos = vec2(float(gl_VertexIndex & 1),
                                float(gl_VertexIndex >> 1));
                gl_Position = vec4(pos * 2.0 - 1.0, 0.0, 1.0);
            }
        );
        VkShaderModule fs = qoCreateShaderModuleGLSL(t_device, FRAGMENT,
            layout(location = 0) out vec4 f_color;

            void main()
            {
                f_color = vec4(0.0, 1.0, 0.0, 1.0);
            }
        );

        gfx_pipeline = qoCreateGraphicsPipeline(t_device, t_pipeline_cache,
            &(QoExtraGraphicsPipelineCreateInfo) {
                QO_EXTRA_GRAPHICS_PIPELINE_CREATE_INFO_DEFAULTS,
                .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP,
                .vertexShader = vs,
                .fragmentShader = fs,
                .pNext = &(VkGraphicsPipelineCreateInfo) {
                    .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
                    .flags = VK_PIPELINE_CREATE_DESCRIPTOR_BUFFER_BIT_EXT,
                    .pVertexInputState = &(VkPipelineVertexInputStateCreateInfo) {
                        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
                    },
                    .layout = db_layout,
                    .renderPass = t_render_pass,
                    .subpass = 0,
                },
            });
    }

    const VkDescriptorBufferBindingInfoEXT db_binding = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_BUFFER_BINDING_INFO_EXT,
        .address = db_addr,
        .usage = VK_BUFFER_USAGE_RESOURCE_DESCRIPTOR_BUFFER_BIT_EXT |
                 VK_BUFFER_USAGE_SAMPLER_DESCRIPTOR_BUFFER_BIT_EXT,
    };
    const uint32_t db_index = 0;

    VkCommandBuffer cmd = t_cmd_buffer;

    /* 1. Descriptor buffer dispatch on the compute bind point. */
    vkCmdBindDescriptorBuffersEXT(cmd, 1, &db_binding);
    vkCmdSetDescriptorBufferOffsetsEXT(cmd, VK_PIPELINE_BIND_POINT_COMPUTE,
                                       db_layout, 0, 1, &db_index,
                                       &db_set_offset);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, db_pipeline);
    vkCmdPushConstants(cmd, db_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0,
                       sizeof(struct push),
                       &(struct push) { 0, expected[0] });
    vkCmdDispatch(cmd, 1, 1, 1);
    compute_barrier(cmd);

    /* 2. Dispatch in another binding mode on the compute bind point. This
     *    overwrites the compute bind point's driver push constants union.
     */
    if (params->other_mode == OTHER_MODE_LEGACY) {
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE,
                                legacy_layout, 0, 1, &legacy_set, 0, NULL);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, other_pipeline);
        vkCmdPushConstants(cmd, legacy_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0,
                           sizeof(struct push),
                           &(struct push) { 1, expected[1] });
    } else {
        GET_DEVICE_FUNCTION_PTR(vkCmdBindResourceHeapEXT);
        vkCmdBindResourceHeapEXT(cmd, &heap.bind_info);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, other_pipeline);
    }
    vkCmdDispatch(cmd, 1, 1, 1);
    compute_barrier(cmd);

    /* 3. Rebind exactly the same descriptor buffer & offsets. */
    vkCmdBindDescriptorBuffersEXT(cmd, 1, &db_binding);
    vkCmdSetDescriptorBufferOffsetsEXT(cmd, VK_PIPELINE_BIND_POINT_COMPUTE,
                                       db_layout, 0, 1, &db_index,
                                       &db_set_offset);

    /* 4. Optionally let the graphics bind point be the first to flush in
     *    BUFFER mode.
     */
    if (params->graphics_flush) {
        vkCmdSetDescriptorBufferOffsetsEXT(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                           db_layout, 0, 1, &db_index,
                                           &db_set_offset);
        vkCmdBeginRenderPass(cmd,
            &(VkRenderPassBeginInfo) {
                .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
                .renderPass = t_render_pass,
                .framebuffer = t_framebuffer,
                .renderArea = { { 0, 0 }, { t_width, t_height } },
                .clearValueCount = 1,
                .pClearValues = (VkClearValue[]) {
                    { .color = { .float32 = { 1.0, 0.0, 0.0, 1.0 } } },
                },
            }, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, gfx_pipeline);
        vkCmdDraw(cmd, 4, 1, 0, 0);
        vkCmdEndRenderPass(cmd);
    }

    /* 5. Descriptor buffer dispatch on the compute bind point again. */
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, db_pipeline);
    vkCmdPushConstants(cmd, db_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0,
                       sizeof(struct push),
                       &(struct push) { 2, expected[2] });
    vkCmdDispatch(cmd, 1, 1, 1);

    vkCmdPipelineBarrier(cmd,
                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         VK_PIPELINE_STAGE_HOST_BIT,
                         0, 1,
                         &(VkMemoryBarrier) {
                             .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                             .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
                             .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
                         }, 0, NULL, 0, NULL);

    qoEndCommandBuffer(cmd);
    qoQueueSubmit(t_queue, 1, &cmd, VK_NULL_HANDLE);
    qoQueueWaitIdle(t_queue);

    bool pass = true;
    for (uint32_t i = 0; i < NUM_RESULTS; i++) {
        if (results[i] != expected[i]) {
            logi("results[%u] = 0x%08x, expected 0x%08x",
                 i, results[i], expected[i]);
            pass = false;
        }
    }

    /* With graphics_flush the framework also compares the rendered image
     * against the green reference.
     */
    if (!pass)
        t_fail();

    if (!params->graphics_flush)
        t_pass();
}

static VkPipeline
create_color_pipeline(VkPipelineLayout layout, VkPipelineCreateFlags2 flags,
                      const void *stage_pnext)
{
    VkShaderModule vs = qoCreateShaderModuleGLSL(t_device, VERTEX,
        void main()
        {
            vec2 pos = vec2(float(gl_VertexIndex & 1),
                            float(gl_VertexIndex >> 1));
            gl_Position = vec4(pos * 2.0 - 1.0, 0.0, 1.0);
        }
    );
    VkShaderModule fs = qoCreateShaderModuleGLSL(t_device, FRAGMENT,
        layout(location = 0) out vec4 f_color;

        layout(set = 0, binding = 0, std430) readonly buffer Color {
            vec4 color;
        };

        void main()
        {
            f_color = color;
        }
    );

    VkPipeline pipeline;
    VkResult result = vkCreateGraphicsPipelines(t_device, t_pipeline_cache, 1,
        &(VkGraphicsPipelineCreateInfo) {
            .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
            .pNext = &(VkPipelineCreateFlags2CreateInfo) {
                .sType = VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO,
                .flags = flags,
            },
            .stageCount = 2,
            .pStages = (VkPipelineShaderStageCreateInfo[]) {
                {
                    .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                    .pNext = stage_pnext,
                    .stage = VK_SHADER_STAGE_VERTEX_BIT,
                    .module = vs,
                    .pName = "main",
                },
                {
                    .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                    .pNext = stage_pnext,
                    .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
                    .module = fs,
                    .pName = "main",
                },
            },
            .pVertexInputState = &(VkPipelineVertexInputStateCreateInfo) {
                .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
            },
            .pInputAssemblyState = &(VkPipelineInputAssemblyStateCreateInfo) {
                QO_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO_DEFAULTS,
                .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP,
            },
            .pViewportState = &(VkPipelineViewportStateCreateInfo) {
                .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
                .viewportCount = 1,
                .pViewports = &(VkViewport) {
                    0.0f, 0.0f, t_width, t_height, 0.0f, 1.0f,
                },
                .scissorCount = 1,
                .pScissors = &(VkRect2D) { { 0, 0 }, { t_width, t_height } },
            },
            .pRasterizationState = &(VkPipelineRasterizationStateCreateInfo) {
                QO_PIPELINE_RASTERIZATION_STATE_CREATE_INFO_DEFAULTS,
            },
            .pMultisampleState = &(VkPipelineMultisampleStateCreateInfo) {
                QO_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO_DEFAULTS,
            },
            .pDepthStencilState = &(VkPipelineDepthStencilStateCreateInfo) {
                QO_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO_DEFAULTS,
            },
            .pColorBlendState = &(VkPipelineColorBlendStateCreateInfo) {
                QO_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO_DEFAULTS,
                .attachmentCount = 1,
                .pAttachments = (VkPipelineColorBlendAttachmentState[]) {
                    { QO_PIPELINE_COLOR_BLEND_ATTACHMENT_STATE_DEFAULTS },
                },
            },
            .layout = layout,
            .renderPass = t_render_pass,
            .subpass = 0,
        }, NULL, &pipeline);
    t_assert(result == VK_SUCCESS);
    t_cleanup_push_vk_pipeline(t_device, pipeline);
    return pipeline;
}

static VkDeviceAddress
create_color_buffer(float r, float g, float b, float a)
{
    VkDeviceMemory mem;
    VkBuffer buffer = create_bda_buffer(4 * sizeof(float),
                                        VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                        &mem);
    float *map = qoMapMemory(t_device, mem, 0, 4 * sizeof(float), 0);
    map[0] = r;
    map[1] = g;
    map[2] = b;
    map[3] = a;
    return get_buffer_address(buffer);
}

/* graphics-push-reupload:
 *
 * BUFFER -> HEAP -> BUFFER on the graphics bind point only.
 *
 * The descriptor buffer's descriptor points to a green color, the heap's to a
 * red one. The final image must be green.
 */
static void
test_graphics_push_reupload(void)
{
    t_require_ext("VK_EXT_descriptor_buffer");
    t_require_ext("VK_EXT_descriptor_heap");
    t_require_ext("VK_KHR_buffer_device_address");
    t_require_ext("VK_KHR_maintenance5");

    GET_DEVICE_FUNCTION_PTR(vkCmdBindDescriptorBuffersEXT);
    GET_DEVICE_FUNCTION_PTR(vkCmdSetDescriptorBufferOffsetsEXT);
    GET_DEVICE_FUNCTION_PTR(vkCmdBindResourceHeapEXT);

    const VkDeviceAddress green_addr = create_color_buffer(0.0, 1.0, 0.0, 1.0);
    const VkDeviceAddress red_addr = create_color_buffer(1.0, 0.0, 0.0, 1.0);

    VkDescriptorSetLayout db_set_layout = qoCreateDescriptorSetLayout(t_device,
        .flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_DESCRIPTOR_BUFFER_BIT_EXT,
        .bindingCount = 1,
        .pBindings = (VkDescriptorSetLayoutBinding[]) {
            {
                .binding = 0,
                .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                .descriptorCount = 1,
                .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
            },
        });
    VkPipelineLayout db_layout = qoCreatePipelineLayout(t_device,
        .setLayoutCount = 1,
        .pSetLayouts = &db_set_layout);

    struct db db;
    create_db(&db, db_set_layout, green_addr, 4 * sizeof(float));

    struct heap heap;
    create_heap(&heap, red_addr, 4 * sizeof(float));

    VkPipeline db_pipeline =
        create_color_pipeline(db_layout,
                              VK_PIPELINE_CREATE_2_DESCRIPTOR_BUFFER_BIT_EXT,
                              NULL);
    VkPipeline heap_pipeline =
        create_color_pipeline(VK_NULL_HANDLE,
                              VK_PIPELINE_CREATE_2_DESCRIPTOR_HEAP_BIT_EXT,
                              &heap.mapping_info);

    const VkDescriptorBufferBindingInfoEXT db_binding = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_BUFFER_BINDING_INFO_EXT,
        .address = db.addr,
        .usage = VK_BUFFER_USAGE_RESOURCE_DESCRIPTOR_BUFFER_BIT_EXT |
                 VK_BUFFER_USAGE_SAMPLER_DESCRIPTOR_BUFFER_BIT_EXT,
    };
    const uint32_t db_index = 0;

    VkCommandBuffer cmd = t_cmd_buffer;

    vkCmdBeginRenderPass(cmd,
        &(VkRenderPassBeginInfo) {
            .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
            .renderPass = t_render_pass,
            .framebuffer = t_framebuffer,
            .renderArea = { { 0, 0 }, { t_width, t_height } },
            .clearValueCount = 1,
            .pClearValues = (VkClearValue[]) {
                { .color = { .float32 = { 0.0, 0.0, 1.0, 1.0 } } },
            },
        }, VK_SUBPASS_CONTENTS_INLINE);

    /* 1. Descriptor buffer draw (green) */
    vkCmdBindDescriptorBuffersEXT(cmd, 1, &db_binding);
    vkCmdSetDescriptorBufferOffsetsEXT(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                       db_layout, 0, 1, &db_index,
                                       &db.set_offset);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, db_pipeline);
    vkCmdDraw(cmd, 4, 1, 0, 0);

    /* 2. Heap draw (red) */
    vkCmdBindResourceHeapEXT(cmd, &heap.bind_info);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, heap_pipeline);
    vkCmdDraw(cmd, 4, 1, 0, 0);

    /* 3. Descriptor buffer draw again (green), with identical bindings */
    vkCmdBindDescriptorBuffersEXT(cmd, 1, &db_binding);
    vkCmdSetDescriptorBufferOffsetsEXT(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                       db_layout, 0, 1, &db_index,
                                       &db.set_offset);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, db_pipeline);
    vkCmdDraw(cmd, 4, 1, 0, 0);

    vkCmdEndRenderPass(cmd);
    qoEndCommandBuffer(cmd);
    qoQueueSubmit(t_queue, 1, &cmd, VK_NULL_HANDLE);
}

test_define {
    .name = "bug.gitlab-16986.legacy-cross-bind-point",
    .start = test,
    .user_data = &(struct params) {
        .other_mode = OTHER_MODE_LEGACY,
        .graphics_flush = true,
    },
    .image_filename = "32x32-green.ref.png",
    .api_version = VK_API_VERSION_1_4,
    .features = {
      .bufferDeviceAddress = true,
      .descriptorBuffer = true,
    },
};

test_define {
    .name = "bug.gitlab-16986.heap-same-bind-point",
    .start = test,
    .user_data = &(struct params) {
        .other_mode = OTHER_MODE_HEAP,
        .graphics_flush = false,
    },
    .no_image = true,
    .api_version = VK_API_VERSION_1_4,
    .features = {
      .bufferDeviceAddress = true,
      .descriptorBuffer = true,
      .descriptorHeap = true,
    },
};

test_define {
    .name = "bug.gitlab-16986.heap-cross-bind-point",
    .start = test,
    .user_data = &(struct params) {
        .other_mode = OTHER_MODE_HEAP,
        .graphics_flush = true,
    },
    .image_filename = "32x32-green.ref.png",
    .api_version = VK_API_VERSION_1_4,
    .features = {
      .bufferDeviceAddress = true,
      .descriptorBuffer = true,
      .descriptorHeap = true,
    },
};

test_define {
    .name = "bug.gitlab-16986.graphics-push-reupload",
    .start = test_graphics_push_reupload,
    .image_filename = "32x32-green.ref.png",
    .api_version = VK_API_VERSION_1_4,
    .features = {
      .bufferDeviceAddress = true,
      .descriptorBuffer = true,
      .descriptorHeap = true,
    },
};
