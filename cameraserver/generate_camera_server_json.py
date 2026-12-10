#!/usr/bin/env python3

# Copyright (c) FIRST and other WPILib contributors.
# Open Source Software; you can modify and/or share it under the terms of
# the WPILib BSD license file in the root directory of this project.

"""Generate CameraServer.json from CameraServer.json.in."""

import tomllib
from pathlib import Path

script_dir = Path(__file__).resolve().parent
repo_root = script_dir.parent

versions_file = repo_root / "gradle" / "libs.versions.toml"
template_file = script_dir / "CameraServer.json.in"
output_file = script_dir / "CameraServer.json"

opencv_version_placeholder = "@OPENCV_VERSION@"


def main():
    with versions_file.open("rb") as f:
        opencv_version = tomllib.load(f)["versions"]["opencv"]

    contents = template_file.read_text(encoding="utf-8").replace(
        opencv_version_placeholder, opencv_version
    )
    with output_file.open("w", encoding="utf-8", newline="\n") as f:
        f.write(contents)


if __name__ == "__main__":
    main()
