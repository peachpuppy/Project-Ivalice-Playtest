"""Check that managed CMake inputs come from the selected prepared package."""
import re


BASE_SOURCES = {f'authored_cpu{cpu}{suffix}' for cpu in (0, 1) for suffix in ('.c', '.h', '_dispatch.c')}
BASE_SOURCES.update(('cpu0_identity.c', 'cpu1_identity.c', 'abi_globals.inc'))
PROFILE_ROOT = b'set(dev_dir "${CMAKE_CURRENT_LIST_DIR}")'
PROFILE_CLI = b'set(dev_cli "${CMAKE_CURRENT_LIST_DIR}/private_main.c")'
EXTRA_SOURCES = re.compile(rb'set\(dev_cpu([01])_extra_sources'
                           rb'((?: "\$\{CMAKE_CURRENT_LIST_DIR\}/[A-Za-z0-9_]+\.c")*) ?\)')
EXTRA_FILE = re.compile(rb'"\$\{CMAKE_CURRENT_LIST_DIR\}/([A-Za-z0-9_]+\.c)"')
IGNORED_BODY_LIST = re.compile(rb'set\(dev_cpu0_body_sources(?: [^()\r\n]*)?\)')
INCLUDE = re.compile(rb'(?m)^[ \t]*#[ \t]*include\b[ \t]*([^\r\n]*)')
INCLUDE_FILE = re.compile(rb'(?:"([A-Za-z0-9_][A-Za-z0-9_.-]*)"|<([A-Za-z0-9_][A-Za-z0-9_.-]*)>)'
                          rb'[ \t]*(?://[^\r\n]*)?')


def profile_sources(profile):
    lines = [line.strip() for line in profile.splitlines() if line.strip() and not line.lstrip().startswith(b'#')]
    if not lines or lines[0] != PROFILE_ROOT:
        raise ValueError('ordinary prepared CMake profile required')
    sources = set(BASE_SOURCES)
    assignments = set()
    for line in lines[1:]:
        if IGNORED_BODY_LIST.fullmatch(line):
            # Body selection is derived by CMake from the explicit build count.
            continue
        if line == PROFILE_CLI:
            key = b'cli'
            names = ['private_main.c']
        else:
            match = EXTRA_SOURCES.fullmatch(line)
            if not match:
                raise ValueError('unsupported prepared CMake profile')
            key = match[1]
            names = [name.decode('ascii') for name in EXTRA_FILE.findall(match[2])]
            if any(re.fullmatch(r'authored_cpu0_[0-9]+\.c', name) for name in names):
                raise ValueError('prepared CMake extras cannot select CPU0 body shards')
        if key in assignments or len(names) != len(set(names)) or sources.intersection(names):
            raise ValueError('duplicate prepared CMake source or assignment')
        assignments.add(key)
        sources.update(names)
        sources.update(name[:-len('_dispatch.c')]+'.h' for name in names if name.endswith('_dispatch.c'))
    if b'cli' not in assignments:
        sources.add('dev_image.inc')
    return sources


def verify_build_inputs(prepared, mirror, repo, translator):
    required = profile_sources(prepared['profile.cmake'])
    pending = sorted(required)
    public_includes = (repo/'runtime', translator/'recompiler/armv4t',
                       translator/'external/arm-recomp-core/common', translator/'runner/src')
    while pending:
        filename = pending.pop()
        if filename not in prepared:
            raise ValueError('missing current prepared build input: '+filename)
        for include in INCLUDE.finditer(prepared[filename]):
            match = INCLUDE_FILE.fullmatch(include[1].strip())
            if not match:
                raise ValueError('unsupported generated include in '+filename)
            name = (match[1] or match[2]).decode('ascii')
            if name in prepared:
                if name not in required:
                    required.add(name)
                    pending.append(name)
                continue
            mirror_path = mirror/name
            if (name.endswith('.inc') or mirror_path.exists() or mirror_path.is_symlink()
                    or match[1] and not any((directory/name).is_file() for directory in public_includes)):
                raise ValueError('missing current prepared build input: '+name)
    # The managed mirror is flat. A file here can shadow an upstream header
    # even when the include originates from a public source or header.
    unowned = sorted(path.name for path in mirror.iterdir()
                     if path.is_dir() or (path.suffix.lower() in ('.h', '.inc') and path.name not in prepared))
    if unowned:
        raise ValueError('compiler mirror cache cleanup required for unowned inputs: '+', '.join(unowned))
