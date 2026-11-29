"""Complete authored package filenames for tests that mock the actual compiler."""


def prepared_build_inputs(*, private_main=False):
    names = ('authored_cpu0.c', 'authored_cpu0.h', 'authored_cpu0_dispatch.c', 'cpu0_identity.c',
             'authored_cpu1.c', 'authored_cpu1.h', 'authored_cpu1_dispatch.c', 'cpu1_identity.c',
             'abi_globals.inc')
    inputs = {name: b'/* Authored compiler mock input. */\n' for name in names}
    inputs['profile.cmake'] = b'set(dev_dir "${CMAKE_CURRENT_LIST_DIR}")\n'
    if private_main:
        inputs['profile.cmake'] += b'set(dev_cli "${CMAKE_CURRENT_LIST_DIR}/private_main.c")\n'
    else:
        inputs['dev_image.inc'] = b'/* Authored compiler mock image. */\n'
    return inputs


def write_mock_runtime_header(source):
    target = source/'recompiler/armv4t/runtime_arm.h'
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(b'/* Authored compiler mock runtime header. */\n')
