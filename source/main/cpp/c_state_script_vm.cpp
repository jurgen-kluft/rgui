#include "rcore/c_app.h"
#include "rcore/c_log.h"
#include "rcore/c_system.h"

#include "ccore/c_math.h"

#include "ccova/vm.h"
#include "ccova/linked_program.h"
#include "ccova/segment_memory.h"

#include "main/c_app_data.h"
#include "main/c_script_host.h"

namespace ncore
{
    struct app_vm_t
    {
        segment_memory_t        m_external[ExternMemoryBankCount];
        segment_memory_t        m_frame;
        segment_memory_t        m_bss;
        segment_memory_t        m_data;
        segment_memory_t        m_stack;
        call_frame_t*           m_call_frames;
        const linked_program_t* linked_program;
        vm_t                    m_vm;
    };

    void update_script(app_data_t* app_data, u64 now_ms)
    {
        app_vm_t* app_vm = app_data->m_app_vm;
        run_vm(&app_vm->m_vm, now_ms);
    }

    void state_initialize_script_vm(fsm_state_data_t* state_data, app_data_t* app_data, u64 now_ms)
    {
        if (!(app_data->m_script_binary != nullptr))
        {
            to_state_error(state_data);
            return;
        }

        const linked_program_t* program = open_program_image((byte*)app_data->m_script_binary, app_data->m_script_binary_size);
        if (!(program != nullptr))
        {
            to_state_error(state_data);
            return;
        }

        app_vm_t* app_vm       = nsystem::callocate<app_vm_t>();
        app_data->m_app_vm     = app_vm;
        app_vm->linked_program = program;

        const u32 call_frame_capacity = 8;

        const u32 stack_byte_size      = 256;
        const u32 bss_byte_size        = math::alignUp(app_vm->linked_program->m_bss_byte_size, 32);
        const u32 data_data_size       = math::alignUp(app_vm->linked_program->m_data_data.m_size, 32);
        const u32 frame_byte_size      = math::alignUp(call_frame_capacity * app_vm->linked_program->m_frame_byte_size, 32);
        const u32 call_frame_byte_size = call_frame_capacity * sizeof(call_frame_t);

        // Allocate the script VM memory regions
        void* stack_memory       = nsystem::malloc(stack_byte_size);
        void* bss_memory         = nsystem::malloc(bss_byte_size);
        void* data_memory        = nsystem::malloc(data_data_size);
        void* frame_memory       = nsystem::malloc(frame_byte_size);
        void* call_frames_memory = nsystem::malloc(call_frame_byte_size);

        // SRAM rough estimation is < 4 kB, breakdown:
        // - STACK: 256 bytes
        // - BSS: 512 bytes
        // - DATA: 1 kB
        // - CALL FRAMES: 8 * 8 = 64 bytes
        // - FRAME: 512 bytes

        app_vm->m_bss.m_data       = (byte*)bss_memory;
        app_vm->m_bss.m_capacity   = bss_byte_size;
        app_vm->m_bss.m_size       = app_vm->linked_program->m_bss_byte_size;
        app_vm->m_data.m_data      = (byte*)data_memory;
        app_vm->m_data.m_capacity  = data_data_size;
        app_vm->m_data.m_size      = app_vm->linked_program->m_data_data.m_size;
        app_vm->m_frame.m_data     = (byte*)frame_memory;
        app_vm->m_frame.m_capacity = frame_byte_size;
        app_vm->m_frame.m_size     = app_vm->linked_program->m_frame_byte_size;
        app_vm->m_stack.m_data     = (byte*)stack_memory;
        app_vm->m_stack.m_capacity = stack_byte_size;
        app_vm->m_stack.m_size     = 0;
        app_vm->m_call_frames      = (call_frame_t*)call_frames_memory;

        vm_call_frames_t call_frames;
        call_frames.m_capacity = call_frame_capacity;
        call_frames.m_count    = 0;
        call_frames.m_frames   = app_vm->m_call_frames;

        vm_timers_t timers;
        timers.m_capacity    = 8;
        timers.m_duration_ms = (u32*)nsystem::malloc(sizeof(u32) * timers.m_capacity);
        timers.m_end_time_ms = (u64*)nsystem::malloc(sizeof(u64) * timers.m_capacity);

        vm_segments_t segments;
        segments.m_frame    = app_vm->m_frame;
        segments.m_bss      = app_vm->m_bss;
        for (u32 i = 0; i < ExternMemoryBankCount; ++i)
        {
            segments.m_external[i] = app_vm->m_external[i];
        }
        segments.m_data     = app_vm->m_data;
        segments.m_stack    = app_vm->m_stack;

        initialize_vm(&app_vm->m_vm, call_frames, timers, segments);
        register_extern_dispatcher(&app_vm->m_vm, app_data, extern_host_fn);

        to_state_next(&app_data->m_state_data);
    }

}  // namespace ncore