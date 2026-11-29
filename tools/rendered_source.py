"""Exact source-render identity, with only explicit CRLF-to-LF transport folding.

This does not parse/tokenize C or remove comments, whitespace or line splices.
Callers own extraction, allowed grammar and any fixture-specific parameterization.
"""
import hashlib


def rendered_form(text):
    """Return exact Unicode source text with LF line endings; fail on NUL/lone CR.

    Comments, spaces, tabs, operators, literal contents, directives and backslash-
    newline pairs remain character-for-character. CRLF/LF are the only equivalent
    transports. A preserved line splice is not interpreted or removed here.
    """
    if not isinstance(text, str):
        raise TypeError('decoded source text required')
    text = text.replace('\r\n', '\n')
    if '\r' in text or '\x00' in text:
        raise ValueError('NUL and lone CR are outside the source-render contract')
    return text


def rendered_sha256(text):
    """SHA256 of UTF8 rendered_form(text); raw file bytes remain a separate ID."""
    return hashlib.sha256(rendered_form(text).encode('utf-8')).hexdigest()
