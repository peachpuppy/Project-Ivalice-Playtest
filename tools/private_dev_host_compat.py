"""Exact source compatibility for generated development-host reporters."""
import re

REPORTER_MIGRATION = 'dev_startup_return_u64_v1'
LEGACY_REPORTER = br'printf("DEV_STARTUP_RETURN instructions=%u\n",report.instructions)'
WIDE_REPORTER = LEGACY_REPORTER.replace(b'%u', b'%llu')
_CALL = re.compile(rb'\b' + re.escape(LEGACY_REPORTER))
_NON_CODE = re.compile(rb'//[^\r\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'', re.S)


def migrate_success_reporter(source):
    """Widen only the known actual call; preserve comments, strings and newlines."""
    code = _NON_CODE.sub(lambda match: b' ' * len(match[0]), source)
    edits = [match.span() for match in _CALL.finditer(source)
             if code[match.start():match.start()+6] == b'printf']
    for start, end in reversed(edits):
        source = source[:start] + WIDE_REPORTER + source[end:]
    return source
