#!/usr/bin/env python3
"""
test_codec_roundtrip.py - Comprehensive verification of the configuration codec:
  1. Round-trip encoding and decoding of configuration data.
  2. Typo-tolerance testing with Crockford characters (O->0, I->1, L->1, lower/upper, hyphens).
  3. CRC corruption detection test.
  4. NVM coverage omission detection test.
  5. Bounds overflow static_assert verification test.
"""

import sys
import os
import tempfile
import yaml

TEST_DIR = os.path.dirname(os.path.abspath(__file__))
SRC_DIR = os.path.dirname(TEST_DIR)
TOOLS_DIR = os.path.join(SRC_DIR, "tools")

sys.path.insert(0, TOOLS_DIR)
from unpack_config import unpack_config, calculate_crc16, decode_base32, BitReader, CROCKFORD_MAP
from gen_codec import parse_configuration_h, verify_nvm_coverage, CONFIG_H_PATH, CONFIG_CPP_PATH, SCHEMA_DIR

CROCKFORD_ALPHABET = "0123456789ABCDEFGHJKMNPQRSTVWXYZ"

def encode_test_payload(schema, values):
    """Encodes a dictionary of values using the schema rules."""
    buffer = 0
    bits_in_buffer = 0
    payload_bytes = bytearray()

    def write_bits(val, num_bits):
        nonlocal buffer, bits_in_buffer
        for i in range(num_bits - 1, -1, -1):
            bit = (val >> i) & 1
            buffer = (buffer << 1) | bit
            bits_in_buffer += 1
            if bits_in_buffer == 8:
                payload_bytes.append(buffer)
                buffer = 0
                bits_in_buffer = 0

    def write_varint(val):
        while val >= 0x80:
            write_bits((val & 0x7F) | 0x80, 8)
            val >>= 7
        write_bits(val & 0x7F, 8)

    # 1. Version header (6 bits)
    write_bits(schema["schema_version"], 6)

    # 2. Fields
    for f in schema["fields"]:
        name = f["name"]
        enc = f["encoding"]
        val = values.get(name, 0)
        offset = f.get("offset", 0)

        if enc == "varint":
            write_varint(val)
        elif enc in ("string", "vocab"):
            write_bits(0 if val == "internal" or not val else 1, f["bits"])
        elif f.get("cpp_type") == "bool" or (enc == "bits" and f["bits"] == 1 and offset == 0):
            write_bits(1 if val else 0, 1)
        else:
            write_bits(val + offset, f["bits"])

    # Flush payload
    if bits_in_buffer > 0:
        payload_bytes.append(buffer << (8 - bits_in_buffer))
        buffer = 0
        bits_in_buffer = 0

    # 3. Append CRC
    crc = calculate_crc16(bytes(payload_bytes))
    write_bits(crc >> 8, 8)
    write_bits(crc & 0xFF, 8)

    if bits_in_buffer > 0:
        payload_bytes.append(buffer << (8 - bits_in_buffer))

    # Base32 Encode
    b_val = 0
    b_left = 0
    out = []
    for b in payload_bytes:
        b_val = (b_val << 8) | b
        b_left += 8
        while b_left >= 5:
            b_left -= 5
            out.append(CROCKFORD_ALPHABET[(b_val >> b_left) & 0x1F])
    if b_left > 0:
        out.append(CROCKFORD_ALPHABET[(b_val << (5 - b_left)) & 0x1F])

    return "".join(out)

def test_round_trip():
    print("--- Test 1: Full Round-Trip Serialization & Deserialization ---")
    with open(os.path.join(SCHEMA_DIR, "schema_v1.yaml"), "r") as f:
        schema = yaml.safe_load(f)

    test_config = {
        "volumeStep": 20,
        "noiseStep": 5,
        "pttDelay": 15,
        "popcornStep": 3,
        "lcdBrightness": 128,
        "milepostEnable": True,
        "milepostDisplay": True,
        "milepost": 3469,
        "trackNameEnable": True,
        "trackNameId_0": 2,
        "trackNameId_1": 3,
        "directionEnable": True,
        "direction1NameId": 1,
        "direction2NameId": 2,
        "triggerDirection1Only": False,
        "triggerDirection2Only": False,
        "railNameEnable": True,
        "railNameId": 1,
        "axleEnable": True,
        "entranceAxles": 4,
        "minAxles": 8,
        "speedEnable": True,
        "speedUnitsMph": True,
        "speedTypeEnter": True,
        "minSpeed": 10,
        "speedScale": 871,
        "tooSlowInExitMsg": False,
        "lengthEnable": False,
        "detectorTimeout": 5,
        "summaryDisplayTime": 7,
        "msgRepeatTimeout": 30,
        "temperatureEnable": True,
        "temperatureDisplay": True,
        "temperatureReal": True,
        "temperatureUnitsF": True,
        "minTemperatureC": -15,
        "maxTemperatureC": 42,
        "defectHotJournalEnable": True,
        "defectHotJournalAxleRate": 125,
        "defectHotWheelEnable": True,
        "defectHotWheelAxleRate": 125,
        "defectHighImpactWheelEnable": True,
        "defectHighImpactWheelAxleRate": 150,
        "defectDraggingEquipmentEnable": True,
        "defectDraggingEquipmentAxleRate": 250,
        "defectHighLoadEnable": False,
        "defectHighLoadAxleRate": 500,
        "defectWideLoadEnable": False,
        "defectWideLoadAxleRate": 500,
        "defectIntegrityEnable": True,
        "defectIntegrityTrainRate": 100,
        "entranceMessageEnable": True,
        "alertMessageEnable": True,
        "talkOnDefectOnly": False,
        "ordinalTypeId": 2,
        "maxDefects": 3,
        "infrastructureMode": False,
        "vocabSelected": "internal",
        "minAxleTime": 50,
    }

    code = encode_test_payload(schema, test_config)
    print(f"Generated Code ({len(code)} chars): {code}")
    assert len(code) <= 60, f"Code length {len(code)} exceeds 60 characters LCD limit!"

    unpacked, schema_used = unpack_config(code)
    for k, v in test_config.items():
        assert unpacked[k] == v, f"Mismatch on field '{k}': expected {v}, got {unpacked[k]}"

    print(f"[PASS] All {len(test_config)} fields matched with 100% round-trip fidelity.")
    return code

def test_typo_tolerance(code):
    print("\n--- Test 2: Typo Tolerance & Formatting ---")
    # Direct Crockford O->0, I->1, L->1 normalization checks (with valid 0-padded lengths & mixed whitespace/hyphens)
    assert decode_base32("00") == decode_base32("Oo")
    assert decode_base32("10") == decode_base32("Io")
    assert decode_base32("10") == decode_base32("Lo")
    assert decode_base32("01-10") == decode_base32("O I\tL\nO")

    # Apply O/I/L substitutions + tabs/newlines/spaces/hyphens/lowercase to the full config code
    typo_chars = []
    use_i = True
    for ch in code:
        if ch == "0":
            typo_chars.append("O")
        elif ch == "1":
            typo_chars.append("I" if use_i else "L")
            use_i = not use_i
        else:
            typo_chars.append(ch)
    typo_code = "".join(typo_chars)
    formatted = f"{typo_code[:4]}-{typo_code[4:8]} {typo_code[8:12]}\t{typo_code[12:16]}\n{typo_code[16:]}".lower()
    unpacked, _ = unpack_config(formatted)
    assert unpacked["volumeStep"] == 20
    print("[PASS] Successfully decoded lowercase string with O/I/L typos, hyphens, spaces, tabs, and newlines.")

def test_crc_rejection(code):
    print("\n--- Test 3: CRC Corruption Rejection ---")
    # Flip an interior character (never the final symbol, which may contain Base32 trailing zero pad bits)
    idx = len(code) // 2
    replacement = "0" if code[idx] != "0" else "1"
    corrupted = code[:idx] + replacement + code[idx + 1:]
    try:
        unpack_config(corrupted)
        assert False, "Expected CRC failure did not occur!"
    except ValueError as e:
        assert "CRC" in str(e)
        print(f"[PASS] Corrupted string rejected as expected: {e}")

def test_nvm_coverage_guard():
    print("\n--- Test 4: NVM Coverage Guard Check ---")
    _, _, fields = parse_configuration_h(CONFIG_H_PATH)
    # Verify current fields pass and include ordinalTypeId (Audit 1.3 regression check)
    nvm_fields = verify_nvm_coverage(CONFIG_CPP_PATH, fields)
    assert "ordinalTypeId" in nvm_fields, "Expected ordinalTypeId in verified NVM fields!"
    print(f"[PASS] Current configuration passes 100% NVM coverage check ({len(nvm_fields)} fields, including ordinalTypeId).")

    # Remove ordinalTypeId and verify it fails
    no_ordinal_fields = [f for f in fields if f["name"] != "ordinalTypeId"]
    try:
        verify_nvm_coverage(CONFIG_CPP_PATH, no_ordinal_fields)
        assert False, "Expected missing 'ordinalTypeId' error did not trigger!"
    except RuntimeError as e:
        assert "ordinalTypeId" in str(e)
        print("[PASS] Omission of 'ordinalTypeId' caught by NVM guard as expected.")

    # Remove volumeStep and verify it fails
    incomplete_fields = [f for f in fields if f["name"] != "volumeStep"]
    try:
        verify_nvm_coverage(CONFIG_CPP_PATH, incomplete_fields)
        assert False, "Expected missing NVM field error did not trigger!"
    except RuntimeError as e:
        assert "volumeStep" in str(e)
        print("[PASS] Omission of 'volumeStep' caught by NVM guard as expected.")

    # Verify a local-variable alias (non cfg-> argument) in saveConfiguration() is rejected
    fake_cpp = (
        "void saveConfiguration(DetectorConfiguration* cfg)\n"
        "{\n"
        '    uint8_t localCopy = cfg->volumeStep;\n'
        '    preferences.putUChar("vol", localCopy);\n'
        "}\n"
    )
    with tempfile.NamedTemporaryFile("w", suffix=".cpp", delete=False) as tf:
        tf.write(fake_cpp)
        tmp_path = tf.name
    try:
        try:
            verify_nvm_coverage(tmp_path, fields)
            assert False, "Expected unmapped local-variable preferences.put* call to be rejected!"
        except RuntimeError as e:
            assert "localCopy" in str(e)
            print("[PASS] Unmapped local-variable preferences.put* call rejected as expected.")
    finally:
        os.unlink(tmp_path)

def test_base32_padding_validation(code):
    print("\n--- Test 5: Base32 Trailing Padding & Dangling-Char Validation ---")
    # Test valid 1-byte code ("ZW" encodes [0xFF] with 2 zero padding bits)
    assert decode_base32("ZW") == b"\xff"

    # Flip a trailing padding bit ("ZX" has low bit = 1 in padding) -> must reject
    try:
        decode_base32("ZX")
        assert False, "Expected non-zero Base32 padding to be rejected!"
    except ValueError as e:
        assert "padding" in str(e).lower()
        print(f"[PASS] Non-zero Base32 padding rejected: {e}")

    # Dangling extra character (1 char = 5 bits < 1 byte) -> must reject
    try:
        decode_base32("0")
        assert False, "Expected dangling Base32 character to be rejected!"
    except ValueError as e:
        assert "length" in str(e).lower() or "dangling" in str(e).lower()
        print(f"[PASS] Dangling Base32 character rejected: {e}")

    # Also test flipping only a trailing padding bit on the real config code if it has trailing pad bits
    bits_left = (len(code) * 5) % 8
    if bits_left > 0:
        last_val = CROCKFORD_MAP[code[-1]]
        corrupted_pad = code[:-1] + CROCKFORD_ALPHABET[last_val ^ 1]
        try:
            unpack_config(corrupted_pad)
            assert False, "Expected corrupted padding bit on real code to be rejected!"
        except ValueError as e:
            assert "padding" in str(e).lower()
            print(f"[PASS] Corrupted padding bit on config code rejected: {e}")

def test_varint_bounds():
    print("\n--- Test 6: Varint 5-Byte / 32-Bit Bounds Validation ---")
    # Max valid uint32_t (0xFFFFFFFF): 5 bytes, 5th byte = 0x0F
    max_u32_bytes = bytes([0xFF, 0xFF, 0xFF, 0xFF, 0x0F])
    assert BitReader(max_u32_bytes).read_varint() == 0xFFFFFFFF
    print("[PASS] Maximum 32-bit unsigned varint (0xFFFFFFFF) decoded cleanly.")

    # 5th byte with bit 4 set (0x10 -> 2^32) must fail
    try:
        BitReader(bytes([0x80, 0x80, 0x80, 0x80, 0x10])).read_varint()
        assert False, "Expected 33-bit varint to be rejected!"
    except ValueError as e:
        assert "overflow" in str(e).lower()
        print(f"[PASS] 33-bit 5-byte varint rejected: {e}")

    # 6-byte varint (5th byte has continuation bit 0x80 set) must fail
    try:
        BitReader(bytes([0x80, 0x80, 0x80, 0x80, 0x80, 0x01])).read_varint()
        assert False, "Expected 6-byte varint to be rejected!"
    except ValueError as e:
        assert "overflow" in str(e).lower()
        print(f"[PASS] 6-byte varint rejected: {e}")

def encode_raw_with_crc(payload: bytes) -> str:
    crc = calculate_crc16(payload)
    full = payload + bytes([(crc >> 8) & 0xFF, crc & 0xFF])
    b_val = 0
    b_left = 0
    out = []
    for b in full:
        b_val = (b_val << 8) | b
        b_left += 8
        while b_left >= 5:
            b_left -= 5
            out.append(CROCKFORD_ALPHABET[(b_val >> b_left) & 0x1F])
    if b_left > 0:
        out.append(CROCKFORD_ALPHABET[(b_val << (5 - b_left)) & 0x1F])
    return "".join(out)

def test_payload_flush_and_length_validation(code):
    print("\n--- Test 7: Payload Flush-Bit & Trailing-Byte Validation ---")
    raw_bytes = decode_base32(code)
    payload = raw_bytes[:-2]

    # 1. Extra trailing byte appended with valid recomputed CRC -> must reject
    extra_code = encode_raw_with_crc(payload + b"\x00")
    try:
        unpack_config(extra_code)
        assert False, "Expected trailing payload byte to be rejected!"
    except ValueError as e:
        assert "trailing" in str(e).lower()
        print(f"[PASS] Extra trailing payload byte rejected: {e}")

    # 2. Non-zero flush bit in final payload byte (if schema payload isn't byte-aligned) -> must reject
    with open(os.path.join(SCHEMA_DIR, "schema_v1.yaml"), "r") as f:
        schema = yaml.safe_load(f)
    # Count exact bits consumed by valid payload
    reader = BitReader(payload)
    reader.read_bits(6)
    for field in schema["fields"]:
        if field["encoding"] == "varint":
            reader.read_varint()
        else:
            reader.read_bits(field.get("bits", 8))
    if reader.bit_offset != 0:
        bad_payload = bytearray(payload)
        bad_payload[-1] |= 0x01  # Set lowest flush bit (must be 0)
        bad_flush_code = encode_raw_with_crc(bytes(bad_payload))
        try:
            unpack_config(bad_flush_code)
            assert False, "Expected non-zero payload flush bit to be rejected!"
        except ValueError as e:
            assert "flush" in str(e).lower() or "padding" in str(e).lower()
            print(f"[PASS] Non-zero payload flush bit rejected: {e}")

def main():
    print("================================================================")
    print(" RUNNING CONFIGURATION CODEC VERIFICATION SUITE")
    print("================================================================")
    code = test_round_trip()
    test_typo_tolerance(code)
    test_crc_rejection(code)
    test_nvm_coverage_guard()
    test_base32_padding_validation(code)
    test_varint_bounds()
    test_payload_flush_and_length_validation(code)
    print("\n================================================================")
    print(" ALL TESTS PASSED SUCCESSFULLY!")
    print("================================================================")

if __name__ == "__main__":
    main()
