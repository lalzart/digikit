"""Exercise the release gates with synthetic files and no cross compiler."""

import sys

import pytest

from tools.sketchbook import build, toolchains
from tools.sketchbook.profile import replace_once
from tools.sketchbook.stream import BOOT_WORKSPACE, check_stream, header


@pytest.fixture
def inputs(monkeypatch, tmp_path):
    stock = tmp_path / "fixture.syx"
    stock.write_bytes(b"fixture only")
    output = tmp_path / "output"
    monkeypatch.setattr(
        sys, "argv", ["build", "--firmware", str(stock), "--output", str(output)]
    )
    monkeypatch.setattr(
        toolchains, "prepare", lambda: pytest.fail("unexpected tool installation")
    )
    return stock, output


def test_wrong_os_stops_before_tool_installation(inputs):
    stock, output = inputs
    with pytest.raises(ValueError, match="Expected original"):
        build.main()
    assert not output.exists()
    assert stock.read_bytes() == b"fixture only"


def test_check_only_and_existing_destination(monkeypatch, inputs):
    stock, output = inputs
    monkeypatch.setattr(build, "STOCK", build.sha256(stock))
    monkeypatch.setattr(sys, "argv", [*sys.argv, "--check"])
    build.main()
    assert not output.exists()
    sys.argv.pop()
    output.mkdir()
    with pytest.raises(ValueError, match="already exists"):
        build.main()


def test_release_refuses_unexpected_image(monkeypatch, inputs):
    stock, output = inputs
    monkeypatch.setattr(build, "STOCK", build.sha256(stock))
    monkeypatch.setattr(toolchains, "prepare", lambda: ())
    monkeypatch.setattr(build, "assemble", lambda stage, path: (path, "fixture"))
    with pytest.raises(ValueError, match="differs from the reference"):
        build.main()
    assert not output.exists()


@pytest.mark.parametrize("text", ["missing", "old old"])
def test_profile_refuses_ambiguous_source(tmp_path, text):
    path = tmp_path / "fixture.h"
    path.write_text(text)
    with pytest.raises(ValueError, match="Profile mismatch"):
        replace_once(path, "old", "new")
    assert path.read_text() == text


def test_dsp_stream_checks_fill_destinations_and_next_pointer():
    def stream(address, size=32):
        return (
            header(0x5001, 0, 0, size)
            + header(0x101, address, 4, 0)
            + header(0x8001, 0, 0, 0)
        )

    safe = BOOT_WORKSPACE[0] - 4
    assert check_stream(stream(safe))["final_is_last"]
    with pytest.raises(ValueError, match="workspace overlap"):
        check_stream(stream(BOOT_WORKSPACE[0]))
    with pytest.raises(ValueError, match="Stale DSP FIRST"):
        check_stream(stream(safe, 16))
