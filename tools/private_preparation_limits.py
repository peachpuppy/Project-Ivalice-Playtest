"""Finite preparation bounds, independent of runtime bank/version selection."""
INITIAL_BANKS = 2
MAX_PACKAGE_BANKS = 512


def require_bank_capacity(extra, added=1):
    if not isinstance(added, int) or added < 0 or INITIAL_BANKS + len(extra) + added > MAX_PACKAGE_BANKS:
        raise ValueError('package bank limit reached (includes two initial banks)')
