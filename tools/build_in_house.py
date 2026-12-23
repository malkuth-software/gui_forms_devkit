"""Build and package the devkit over the GUI.Forms tapeout its pin names.

    python3 tools/build_in_house.py                     every target in turn
    python3 tools/build_in_house.py --target linux-x64  one target

The in-house build: it links the GUI.Forms SDK that template_harness's
harness/tapeout.py keeps for the configured GUI.Forms clone's HEAD,
compiles the devkit's own sources alone, and packages them with this
repository's packagers into dist/<target>. It builds that tapeout first
when it is missing, and fails when a toolkit source was compiled in its own
build. GitHub's workers build with their own
workflows instead. template_harness is found through
HARNESS_TAPEOUT_TOOLS (its harness/ folder), else in or beside this checkout.
"""
from __future__ import annotations

import argparse
from dataclasses import replace
import json
import os
from pathlib import Path
import sys

ROOT: Path = Path(__file__).resolve().parents[1]


def harness_folder() -> Path:
    candidates: list[Path] = [ROOT / 'template_harness/harness', ROOT.parent / 'template_harness/harness']
    if os.environ.get('HARNESS_TAPEOUT_TOOLS'):
        candidates.insert(0, Path(os.environ['HARNESS_TAPEOUT_TOOLS']))
    folder: Path
    for folder in candidates:
        if (folder / 'tapeout_app.py').is_file():
            return folder
    raise SystemExit('No template_harness with harness/tapeout_app.py: set HARNESS_TAPEOUT_TOOLS to its harness folder')


sys.path.insert(0, str(harness_folder()))
import tapeout_app  # noqa: E402
from tapeout_app import App, Built  # noqa: E402


PROGRAMS: Path = ROOT / 'programs/packaging/programs.json'
# Pocket Reference's build-time tools, which draw its figures and code its pack. Every build runs this host's.
HOST_TOOLS: tuple[str, ...] = ('pocket-reference-figures', 'pocket-reference-pack')


def program_entries(target: str) -> list[dict[str, str]]:
    """What programs.json builds for a target: each enabled program's CMake target and executable."""
    programs: list[dict[str, object]] = json.loads(PROGRAMS.read_text(encoding='utf-8'))['programs']
    entries: list[dict[str, str]] = [program['platforms'][target] for program in programs
                                     if program['enabled'] and target in program['platforms']]
    return [entry for entry in entries if not entry.get('planned')]


def options(built: Built) -> list[str]:
    # No SDK is fetched and no cache restored here, which is what the build guard asks after.
    result: list[str] = ['-DGUI_FORMS_DEVKIT_SDK=' + built.sdk.as_posix(), '-DGUI_FORMS_DEVKIT_ALLOW_FULL_BUILD=ON',
                         '-DGUI_FORMS_DEVKIT_USE_CCACHE=OFF', '-DGUI_FORMS_DEVKIT_BUILD_TESTS=OFF',
                         '-DPOCKET_REFERENCE_COMMIT=' + built.commits['gui_forms']]
    documents: str = ''
    if not built.arguments.host_stage:
        documents = tapeout_app.place_checkout(built, 'gui_forms', built.build / 'gui-forms-docs').as_posix()
    result.append('-DPOCKET_REFERENCE_DOCS=' + documents)
    return result


def package(built: Built) -> list[list[str]]:
    programs: list[str] = [sys.executable, '-B', str(ROOT / 'programs/tools/package_programs.py'),
                           '--platform', built.target, '--build-dir', str(built.build), '--version', built.version,
                           '--out', str(built.output), '--revision', built.revision, '--sdk', str(built.sdk)]
    reference: list[str] = [sys.executable, '-B', str(ROOT / 'pocket_reference/tools/package.py'),
                            '--platform', built.target, '--build', str(built.build / 'pocket_reference'),
                            '--toolkit', str(built.sdk), '--version', built.version, '--output', str(built.output)]
    if built.system == 'linux':
        names: list[str] = ['pocket_reference/PocketReference']
        entry: dict[str, str]
        for entry in program_entries(built.target):
            names += [path.relative_to(built.build).as_posix() for path in built.build.rglob(entry['executable'])
                      if path.is_file()]
        programs += ['--depends', tapeout_app.package_depends(built, tuple(names))]
    elif built.system == 'macos':
        programs += ['--runtime', str(built.runtime)]
        reference += ['--runtime', str(built.runtime)]
    return [programs, reference]


APP: App = App(name='gui_forms_devkit', root=ROOT, targets=HOST_TOOLS, options=options, package=package,
               version=lambda: '1.0.0')


def main() -> int:
    arguments: argparse.Namespace = tapeout_app.parser_of(APP).parse_args()
    host: str = tapeout_app.tapeout.host_label()
    stage: argparse.Namespace = argparse.Namespace(**vars(arguments))
    stage.host_stage, stage.host_tools = True, []
    stage.target, stage.build, stage.no_package = host, ROOT / '.build/in-house' / ('tools-' + host), True
    arguments.host_stage, arguments.host_tools = False, [stage.build / 'pocket_reference']
    status: int = tapeout_app.main_with(APP, stage)
    if status:
        return status
    try:
        platforms: tuple[str, ...] = tapeout_app.targets_of(APP, arguments)
    except tapeout_app.TapeoutError as error:
        print(f'{APP.name}: {error}', file=sys.stderr)
        return 1
    # Each target builds its own programs, so main_with gets one target at a time; it names a target that fails.
    failed: list[str] = []
    target: str
    for target in platforms:
        one: argparse.Namespace = argparse.Namespace(**vars(arguments))
        one.target = target
        targets: tuple[str, ...] = tuple(entry['target'] for entry in program_entries(target))
        if tapeout_app.main_with(replace(APP, targets=('pocket-reference', *targets)), one):
            failed.append(target)
    if failed and len(platforms) > 1:
        print(f'{APP.name}: not built for ' + ', '.join(failed) + '; the errors are above', file=sys.stderr)
    return 1 if failed else 0


if __name__ == '__main__':
    raise SystemExit(main())
