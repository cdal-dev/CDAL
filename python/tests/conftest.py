"""Shared read-only fixture binaries so real-time AV on Windows scans them once per worker session."""

from __future__ import annotations

from pathlib import Path

import pytest

from cdal_tools import fixture


@pytest.fixture(scope="session")
def fixture_exe(tmp_path_factory: pytest.TempPathFactory) -> Path:
    path = tmp_path_factory.mktemp("pe_fixtures") / "fixture.exe"
    path.write_bytes(fixture.build_image())
    return path


@pytest.fixture(scope="session")
def pack_images(tmp_path_factory: pytest.TempPathFactory) -> tuple[Path, Path]:
    root = tmp_path_factory.mktemp("pack_fixtures")
    ref = root / "ref.exe"
    new = root / "new.exe"
    ref.write_bytes(fixture.build_pack_image(False))
    new.write_bytes(fixture.build_pack_image(True))
    return ref, new
