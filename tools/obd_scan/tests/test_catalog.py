import pathlib
import sys

import pytest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2]))

from obd_scan import catalog as cat


def test_read_modes_allowed():
    for req in ["0100", "010C", "0902", "22F446", "03"]:
        cat.validate_request(req)          # must not raise


@pytest.mark.parametrize("req", [
    "2EF190AA",   # write data by identifier
    "310112",     # routine control
    "2F110303",   # I/O control
    "1101",       # ECU reset
    "14FFFFFF",   # clear DTCs
    "2701",       # security access
    "1003",       # session control
    "2803",       # communication control
    "8502",       # control DTC setting
])
def test_write_modes_rejected(req):
    with pytest.raises(cat.UnsafeRequest):
        cat.validate_request(req)


def test_malformed_request_rejected():
    for bad in ["", "2", "ZZ", "22F4"]:      # odd/short/non-hex
        with pytest.raises(cat.UnsafeRequest):
            cat.validate_request(bad)


def test_at_allowlist():
    cat.validate_at("ATZ")
    cat.validate_at("AT SH 7E0")
    with pytest.raises(cat.UnsafeRequest):
        cat.validate_at("ATPP 2F SV 01")     # programmable-parameter write


def test_preset_validation_rejects_unsafe_block():
    bad = cat.VehiclePreset(
        name="bogus",
        blocks=[cat.Block("evil", prefix=0x2EF1)],   # mode 2E in a sweep block
        probes=["0100"],
    )
    with pytest.raises(cat.UnsafeRequest):
        cat.validate_preset(bad)


def test_shipped_presets_are_safe():
    for preset in cat.PRESETS.values():
        cat.validate_preset(preset)          # must not raise


def test_shipped_headers_are_safe():
    # IMPORTANT 5: validate_preset() covers probes/blocks but not
    # Header.at_sh/at_sp/at_cp -- the other data-driven input to the
    # transmit path. Every catalog header (curated GM list AND any
    # hand-authored future header, e.g. Ford/BMW) must pass the same
    # AT-allowlist gate at startup.
    cat.validate_headers(cat.HEADERS_11BIT + cat.HEADERS_29BIT)   # must not raise


def test_validate_headers_rejects_malformed_header():
    bad = cat.Header("evil", at_sh="7E0\rATPP0CSV01", at_sp="6")
    with pytest.raises(cat.UnsafeRequest):
        cat.validate_headers([bad])


def test_header_render():
    h = next(h for h in cat.HEADERS_11BIT if h.name == "7E0")
    assert h.at_sh == "7E0" and h.at_sp == "6" and h.at_cp is None
    h29 = next(h for h in cat.HEADERS_29BIT if h.name == "18DA10F1")
    assert h29.at_sh == "DA10F1" and h29.at_sp == "7" and h29.at_cp == "18"


def test_block_expands_to_requests():
    b = cat.Block("22F4xx", prefix=0x22F4, lo=0x00, hi=0x02)
    assert list(b.requests()) == ["22F400", "22F401", "22F402"]


def test_block_expands_to_requests_3byte_prefix():
    # A 3-byte prefix (service + 2-byte extended PID) must render at full
    # width — this is the missing coverage the review flagged.
    b = cat.Block("221Exx", prefix=0x221E00, lo=0x00, hi=0x02)
    assert list(b.requests()) == ["221E0000", "221E0001", "221E0002"]


# --- Command-smuggling: embedded CR/LF/NUL must not slip past the validator
# by hiding from the whitespace-stripped string the validator inspects while
# still being transmitted verbatim to an ELM327, which treats CR as a command
# terminator. ---------------------------------------------------------------

def test_embedded_cr_smuggled_write_rejected():
    # "0100" looks like an innocuous mode-01 read to a validator that strips
    # all whitespace before checking — but the adapter sees two commands:
    # "0100" and "2EF190AA" (write data by identifier).
    with pytest.raises(cat.UnsafeRequest):
        cat.validate_request("0100\r2EF190AA")


def test_embedded_lf_smuggled_write_rejected():
    with pytest.raises(cat.UnsafeRequest):
        cat.validate_request("0100\n2EF190AA")


def test_embedded_null_byte_rejected():
    with pytest.raises(cat.UnsafeRequest):
        cat.validate_request("0100\x002EF190AA")


def test_embedded_cr_smuggled_at_write_rejected():
    # An allowed ATSH prefix hiding a persistent ATPP programmable-parameter
    # write behind an embedded CR.
    with pytest.raises(cat.UnsafeRequest):
        cat.validate_at("ATSH 7E0\rATPP 0C SV 01")


def test_at_suffix_smuggling_rejected():
    # No CR needed at all: an allowed ATSH prefix with an unbounded,
    # non-hex suffix that forms a different command entirely.
    with pytest.raises(cat.UnsafeRequest):
        cat.validate_at("ATSHATPP0CSV01")


@pytest.mark.parametrize("cmd", [
    "ATZ", "ATE0", "ATL0", "ATS0", "ATAT2", "ATST19", "ATSP0", "ATSP6",
    "ATSP7", "ATDP", "ATCP18", "ATSH7E0", "ATSHDA10F1", "ATRV", "ATI",
])
def test_legitimate_at_commands_still_allowed(cmd):
    cat.validate_at(cmd)          # must not raise — regression guard


def test_overlong_request_rejected():
    # Comfortably longer than any legitimate request; belt-and-braces
    # against pathological input regardless of hex-well-formedness.
    with pytest.raises(cat.UnsafeRequest):
        cat.validate_request("01" + "00" * 20)


def test_atcea_allowlisted():
    cat.validate_at("ATCEA12")      # BMW extended-addressing target — must pass
    cat.validate_at("ATCEA")        # bare = turn extended addressing OFF


def test_bmw_headers_validate():
    # Every AT command a BMW header can emit must pass the startup gate.
    cat.validate_headers(cat.BMW_HEADERS)


def test_bmw_preset_registered_and_valid():
    p = cat.PRESETS["bmw"]
    cat.validate_preset(p)
    cat.validate_headers(p.headers)
    assert "22DA25" in p.probes                     # the go/no-go DID
    names = {h.name for h in p.headers}
    assert {"BMW-612", "BMW-618"} <= names


def test_read_only_guard_rejects_writes():
    # Re-proof: no addressing change ever lets a write service through.
    for w in ("10", "1003", "2EF190AA", "31010203", "2FAB", "27"):
        try:
            cat.validate_request(w)
            assert False, f"write {w!r} was not rejected"
        except cat.UnsafeRequest:
            pass


def test_allowed_modes_is_exactly_the_read_services():
    # SAFETY INVARIANT: the scanner runs on other people's vehicles and must never
    # transmit a write. This pins the allowlist to the four OBD READ services
    # (01 current data, 03 stored DTCs, 09 vehicle info, 22 ReadDataByIdentifier).
    # If this fails, someone widened the allowlist — do NOT "fix" it by editing this
    # test; a write service in ALLOWED_MODES breaks the read-only-by-construction guarantee.
    from obd_scan import catalog as cat
    assert cat.ALLOWED_MODES == frozenset({0x01, 0x03, 0x09, 0x22})


def test_presets_never_sweep_chassis_modules():
    # SAFETY: a powertrain scan must never probe the ADAS/chassis headers. On a
    # 2018 Audi Q5, 7E4 is a driver-assist module and reading it tripped
    # pre-sense warnings.
    #
    # 7E5 is NOT in this set, and the omission is deliberate. radiohound pulled
    # OBDb's signalsets (radiohound/obd-discover#9): on Audi, VW, Porsche and
    # Skoda alike, 7E2/7E3/7E4/7E6/7E7 document ZERO signals while 7E5 carries
    # 575 -- all high-voltage battery (537 HVBAT_*, 37 BMS_*). It is a battery
    # module, not the ADAS module the warning is about. Excluding it cost the
    # entire HV dataset on any electrified VAG car and protected nothing.
    for name, preset in cat.PRESETS.items():
        names = {h.name for h in preset.headers}
        bad = names & {"7E3", "7E4", "7E6", "7E7"}
        assert not bad, f"preset {name} sweeps chassis/ADAS module(s) {bad}"


def test_only_the_ev_preset_may_reach_the_hv_battery_header():
    # 7E5 is allowed, but not everywhere: it has never been probed on a
    # non-electrified VAG car, and the evidence for it is OBDb crowd data about
    # electrified ones. Opting in is an explicit --vehicle choice, so a scan of
    # a 2.0T Q5 cannot reach it by accident.
    for name, preset in cat.PRESETS.items():
        has = "7E5" in {h.name for h in preset.headers}
        assert has == (name == "audi-ev"), \
            f"preset {name} {'must not' if has else 'must'} carry 7E5"


def test_audi_preset_is_unchanged_by_the_ev_split():
    # The car we actually own is a 2018 2.0T. Its header set must stay exactly
    # what it has always been -- the EV preset is additive, not a rewrite.
    assert {h.name for h in cat.PRESETS["audi"].headers} == {"7DF", "7E0", "7E1"}


def test_audi_ev_adds_only_the_battery_header():
    assert {h.name for h in cat.PRESETS["audi-ev"].headers} == \
        {"7DF", "7E0", "7E1", "7E5"}


def test_audi_ev_is_never_selected_automatically_from_a_vin():
    # A VIN cannot say whether a VAG car is electrified -- WAU/WA1 cover both --
    # so auto-detection must keep landing on the safe preset. Picking the EV one
    # is a decision a person makes, per [[one-binary-principle]].
    assert cat.preset_for_vin("WAU0123456789ABCD") == "audi"
    assert cat.preset_for_vin("WA10123456789ABCD") != "audi-ev"
    assert "audi-ev" not in cat.WMI_PRESET.values()


def test_preset_for_vin_maps_wmi():
    assert cat.preset_for_vin("WAU0123456789ABCD") == "audi"
    assert cat.preset_for_vin("1FT0123456789ABCD") == "ford"
    assert cat.preset_for_vin("1GT0123456789ABCD") == "gm"
    assert cat.preset_for_vin("WBA0123456789ABCD") == "bmw"
    assert cat.preset_for_vin("wau0123456789abcd") == "audi"   # case-insensitive


def test_nissan_preset_is_powertrain_only():
    assert cat.preset_for_vin("1N60123456789ABCD") == "nissan"
    preset = cat.PRESETS["nissan"]
    assert {h.name for h in preset.headers} == {"7DF", "7E0", "7E1"}
    assert "22111F" in {r for b in preset.blocks for r in b.requests()}


def test_preset_for_vin_unknown_is_none():
    assert cat.preset_for_vin("JHM0123456789ABCD") is None     # Honda — not mapped
    assert cat.preset_for_vin("") is None
    assert cat.preset_for_vin("WA") is None
    assert cat.preset_for_vin(None) is None


def test_all_known_headers_includes_preset_headers():
    # run_log reconstructs a hit's header by name from this set; it must include
    # the base pools AND preset-specific headers (BMW's extended 612/618), or
    # logging a BMW drive crashes.
    names = {h.name for h in cat.all_known_headers()}
    for n in ("7DF", "7E0", "7E1", "BMW-612", "BMW-618"):
        assert n in names, f"{n} missing from all_known_headers()"


def test_parse_vin_from_payload():
    vin = "WAU0123456789ABCD"
    # classify() strips '49 02'; payload = count byte (0x01) + 17 ASCII VIN bytes
    assert cat.parse_vin_from_payload(b"\x01" + vin.encode("ascii")) == vin
    # bare 17 bytes (no count) also parse
    assert cat.parse_vin_from_payload(vin.encode("ascii")) == vin
    # too short / empty / non-ASCII -> None
    assert cat.parse_vin_from_payload(b"") is None
    assert cat.parse_vin_from_payload(b"\x01\x02\x03") is None
    assert cat.parse_vin_from_payload(b"\xff" * 17) is None


def test_jeep_preset_targets_the_29bit_tcm_not_11bit():
    """The Wagoneer's transmission answers on 29-bit DA18F1, not 11-bit 7E1.

    A captured 2024 Wagoneer lists 7E1.7E9.2204FE as UNSUPPORTED, so the Grand
    Cherokee's 11-bit ATF path does NOT transfer. Getting this backwards would
    make the whole scan silently return nothing from the transmission, which is
    the one module the scan exists to reach.
    """
    preset = cat.PRESETS["jeep"]
    names = {h.name for h in preset.headers}
    assert "18DA18F1" in names, "TCM must be reachable on the 29-bit path"
    assert "7E1" not in names, "11-bit 7E1 is confirmed dead on the Wagoneer"
    tcm = next(h for h in preset.headers if h.name == "18DA18F1")
    assert tcm.at_sp == "7" and tcm.at_cp == "18"      # 29-bit/500k needs both


def test_jeep_preset_excludes_non_powertrain_modules():
    """DAC7 (tire pressure) and DA30 (wheel speeds / lateral G) are alive on the
    vehicle but are not powertrain. Same rule that keeps 7E3-7E7 out of the
    11-bit pool after the Audi 7E4 pre-sense incident."""
    names = {h.name for h in cat.PRESETS["jeep"].headers}
    assert "18DAC7F1" not in names
    assert "18DA30F1" not in names


def test_jeep_sweeps_the_block_holding_the_atf_candidate():
    """2204FE is the reason this preset exists — the sweep must actually cover it.

    Both are now CONFIRMED on a real 2022 Wagoneer (2026-08-01): 2204FE answered
    with 6204FE6F7576 and 22051A with 62051ADD."""
    reqs = {r for b in cat.PRESETS["jeep"].blocks for r in b.requests()}
    assert "2204FE" in reqs        # ATF temp — CONFIRMED on-car, returns 3 bytes
    assert "22051A" in reqs        # gear — CONFIRMED on-car, byte-exact with the capture


def test_jeep_keeps_11bit_headers_as_silent_controls():
    """7DF and 7E0 were both proven SILENT on the real Wagoneer (NO DATA, zero
    PIDs). They are kept anyway, on purpose, and this test stops a well-meaning
    cleanup from deleting them.

    They cost 4 census probes and nothing in the sweep — cmd_sweep only targets
    headers the census marked alive. Their value is evidential: without them the
    scan cannot distinguish "the 11-bit path is dead on this platform" from
    "nobody asked the 11-bit path."
    """
    names = {h.name for h in cat.PRESETS["jeep"].headers}
    assert "7DF" in names, "11-bit control header must be retained (proves 11-bit is dead)"
    assert "7E0" in names, "11-bit control header must be retained (proves 11-bit is dead)"


def test_jeep_targets_the_29bit_functional_header():
    """Mode 01 is only reachable on DB33F1: the on-car census found 53 supported
    PIDs there versus zero on 11-bit 7E0. Losing this header would cost every
    standard PID on the platform."""
    preset = cat.PRESETS["jeep"]
    fn = next((h for h in preset.headers if h.name == "18DB33F1"), None)
    assert fn is not None, "29-bit functional header carries all Mode-01 data here"
    assert fn.at_sp == "7" and fn.at_cp == "18"        # 29-bit/500k needs both


def test_jeep_note_does_not_resurrect_the_disproven_oil_temp_claim():
    """An earlier revision claimed engine oil temp 015C was supported on DB33F1.
    The on-car census bitmask disproved it (PID 0x5C absent while 0x5E/0x60/0x62/
    0x63 are present, so the walk did reach that range). The note must not assert
    support again without a new capture."""
    note = cat.PRESETS["jeep"].note
    assert "015C" in note, "the correction itself should stay recorded"
    assert "NOT supported" in note, "015C must be recorded as unsupported, not supported"


def test_jeep_wmi_resolves_for_auto_detect():
    assert cat.preset_for_vin("1C40123456789ABCD") == "jeep"


def test_anchor_mirrors_are_the_j1979_f4xx_form():
    # J1979 reserves DIDs F400-F4FF for the Mode-01 PIDs re-served over
    # Mode 22, so the mirror of PID xx is DID F4xx.
    assert cat.ANCHOR_MIRRORS["coolant"] == "22F405"     # 0105 -> 22F405
    assert cat.ANCHOR_MIRRORS["maf"] == "22F410"         # 0110 -> 22F410
    assert cat.ANCHOR_MIRRORS["ambient"] == "22F446"     # 0146 -> 22F446
    assert set(cat.ANCHOR_MIRRORS) == set(cat.ANCHORS)
    # Mirrors must pass the read-only gate like any other request the tool sends.
    for req in cat.ANCHOR_MIRRORS.values():
        cat.validate_request(req)
