"""Shared pattern names for selecting, replaying, and retaining an ARM9 preparation."""
TASK_PATTERNS = ('r1_task_entries', 'r1_task_memory_entries', 'r1_nested_task_entries')
CALLBACK_PATTERNS = ('r1_callback_field', 'r1_paired_task_fields', 'r1_fifo_channel', 'r2_factory_arguments', 'r1_c8_callbacks', 'indexed_event_callbacks', *TASK_PATTERNS)
REPLAYED_PATTERNS = ('cmp_mov_zero', 'signed_two_bound', 'signed_two_bound_mov_zero',
                     'signed_two_bound_ldr_word', 'stack_reload_bhi', *CALLBACK_PATTERNS)
