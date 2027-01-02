"""Recognize an unfinished FFTA2 EEPROM write from a retained pre-session save."""
from struct import unpack_from


EEPROM_SIZE = 0x10000
DIRECTORY_SIZE = 0xDC
ENTRY_SIZE = 0x2C
REGULAR_SIZE = 0x3408
QUICK_SIZE = 0x1608
REGULAR_BASE = 2 * DIRECTORY_SIZE
QUICK_BASE = REGULAR_BASE + 4 * REGULAR_SIZE


def _signature():
    result = bytearray()
    state = 5
    for _ in range(32):
        state = (state * 5 + 1) & 0xff
        result.append(state)
    return bytes(result)


DIRECTORY_SIGNATURE = _signature()


def _has_directory_checksum(block):
    # The game zeros the checksum word and accumulates each signed byte plus
    # the number of bytes remaining, including the current byte.
    checksum = DIRECTORY_SIZE * (DIRECTORY_SIZE + 1) // 2 + sum(memoryview(block)[4:].cast('b'))
    return unpack_from('<I', block)[0] == checksum


def is_whole_save(data):
    """False when neither of the two lists of saves has its checksum right.

    The game rewrites one list at a time, so one of them is right even after a write that was cut off. Without either,
    the game cannot find any save: the file is damaged or was not made by the game."""
    return len(data) == EEPROM_SIZE and any(
        _has_directory_checksum(data[base:base + DIRECTORY_SIZE]) for base in (0, DIRECTORY_SIZE))


def has_damaged_list(data):
    """True when one of the two lists of saves is damaged, or both. The game needs only the newer one."""
    return len(data) == EEPROM_SIZE and not all(
        _has_directory_checksum(data[base:base + DIRECTORY_SIZE]) for base in (0, DIRECTORY_SIZE))


def _directory_valid(block):
    """Match the original directory signature, game checksum and scratch entry."""
    return (len(block) == DIRECTORY_SIZE and block[12:44] == DIRECTORY_SIGNATURE
            and _has_directory_checksum(block)
            and any(block[i + 5] for i in range(ENTRY_SIZE, DIRECTORY_SIZE, ENTRY_SIZE)))


def _newer_directory(data):
    """Which of the two lists of saves the game takes when both are whole: 0 or 1."""
    first = unpack_from('<I', data, 4)[0]
    second = unpack_from('<I', data, DIRECTORY_SIZE + 4)[0]
    return 0 if first > second else 1  # Original tie handling selects copy 1.


def has_lost_last_save(data, copy):
    """True when the newer list of saves is damaged in `data`, but whole in `copy`, and the older one is the same.

    The game then takes the older list and goes back to the save before, without a word. The bytes of `data` alone do
    not prove that: which list is newer is written in the lists themselves, and a damaged one can also belong to a save
    that was cut off and never counted."""
    if len(data) != EEPROM_SIZE or len(copy) != EEPROM_SIZE:
        return False
    newer = _newer_directory(copy) * DIRECTORY_SIZE
    older = DIRECTORY_SIZE - newer
    return (data[older:older + DIRECTORY_SIZE] == copy[older:older + DIRECTORY_SIZE]
            and _directory_valid(copy[newer:newer + DIRECTORY_SIZE])
            and not _directory_valid(data[newer:newer + DIRECTORY_SIZE]))


def _recognized_directories(data):
    return all(unpack_from('<I', data, base + entry)[0] == 0x12345678
               for base in (0, DIRECTORY_SIZE)
               for entry in range(ENTRY_SIZE, DIRECTORY_SIZE, ENTRY_SIZE))


# Both directories of a chip that the game has formatted but never saved to (measured with the real
# game): checksum, zeros where the signature goes later, and four entries that list nothing.
EMPTY_DIRECTORY = bytes.fromhex('46630000') + bytes(ENTRY_SIZE - 4) + (
    bytes.fromhex('78563412') + bytes(ENTRY_SIZE - 4)) * 4


def holds_no_save(data):
    """True for the chip the game leaves when it is closed before the first save of a new game."""
    return len(data) == EEPROM_SIZE and data[:REGULAR_BASE] == 2 * EMPTY_DIRECTORY


def is_interrupted_first_save(data):
    """For a new chip, recognize a directory stopped at a page boundary before publication."""
    if len(data) != EEPROM_SIZE or not _recognized_directories(data):
        return False
    page_bytes = 128  # The EEPROM file advances one aligned page at a time in dev_save.cpp.
    signature_start = 12  # Directory header before the game's signature.
    for base in (0, DIRECTORY_SIZE):
        other = DIRECTORY_SIZE - base
        if data[other:other + DIRECTORY_SIZE] != EMPTY_DIRECTORY:
            continue
        block = data[base:base + DIRECTORY_SIZE]
        if _has_directory_checksum(block):
            continue  # Keep even unfamiliar slot layouts with a complete checksum.
        first_page_end = page_bytes - base % page_bytes
        for end in range(first_page_end, DIRECTORY_SIZE, page_bytes):
            # The second directory starts late in a page. Its first write covers
            # only part of the signature, leaving the formatted tail untouched.
            prefix = DIRECTORY_SIGNATURE[:end - signature_start]
            if block.startswith(prefix, signature_start) and block[end:] == EMPTY_DIRECTORY[end:]:
                return True
    return False


def only_uncommitted_changes(before, after):
    """True only when the game has no newly committed slot state to promote.

    Recognize the selected directory of the starting save. A regular or Quick
    Save writes a spare physical record, optionally its unused Quick annex,
    then publishes a checksummed directory. An interrupted payload or directory
    write can change thousands of bytes while leaving the prior slot selected.
    Unrecognized formats and successful directory updates keep normal promotion.
    """
    if len(before) != EEPROM_SIZE or len(after) != EEPROM_SIZE or before == after:
        return False
    if holds_no_save(before):
        # The first save of a new game counts once one of the directories lists it.
        return not any(_directory_valid(after[base:base + DIRECTORY_SIZE]) for base in (0, DIRECTORY_SIZE))
    if not _recognized_directories(before):
        return False
    index = _newer_directory(before)
    base = index * DIRECTORY_SIZE
    selected = before[base:base + DIRECTORY_SIZE]
    if not _directory_valid(selected):
        return False

    # A changed, valid directory may be a new regular save, Quick Save, a
    # consumed Quick Save with the same sequence, or a repaired backup.
    for base in (0, DIRECTORY_SIZE):
        new = after[base:base + DIRECTORY_SIZE]
        if new != before[base:base + DIRECTORY_SIZE] and _directory_valid(new):
            return False

    entries = [selected[i + 4:i + 8] for i in range(ENTRY_SIZE, DIRECTORY_SIZE, ENTRY_SIZE)]
    if any(used not in (0, 1) or spare not in (0, 1)
           or kind not in (0, 1, 2, 255) or annex not in (0, 1, 255)
           for used, spare, kind, annex in entries):
        return False
    spare_records = [i for i, entry in enumerate(entries) if entry[1]]
    if len(spare_records) != 1:
        return False
    spare = spare_records[0]
    start = REGULAR_BASE + spare * REGULAR_SIZE
    # The game can write the alternate Quick annex before publishing its
    # directory. Protect that annex if the current Quick Save references it.
    annex_in_use = any(used and not reserved and kind == 2 and annex == index
                       for used, reserved, kind, annex in entries)
    quick_start = QUICK_BASE + index * QUICK_SIZE
    if (before[REGULAR_BASE:start] != after[REGULAR_BASE:start]
            or before[start + REGULAR_SIZE:quick_start] != after[start + REGULAR_SIZE:quick_start]):
        return False
    last = quick_start if annex_in_use else quick_start + QUICK_SIZE
    return before[last:] == after[last:]
