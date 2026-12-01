"""Static checks: the devkit's build-time tools go through GUI.Forms' host-tool
mechanism (the SDK's GUIFormsHostTools.cmake), so a cross build runs a native
build's and never a target program. Reads the CMake sources only."""
from __future__ import annotations

import re
import unittest
from pathlib import Path

DEVKIT: Path = Path(__file__).resolve().parents[2]
# The executables the devkit builds and runs at build time.
BUILD_TIME_TOOLS: tuple[str, ...] = ('pocket-reference-figures', 'pocket-reference-pack')


def custom_commands(text: str) -> list[str]:
    """The argument text of every add_custom_command and add_custom_target."""
    found: list[str] = []
    match: re.Match[str]
    for match in re.finditer(r'\badd_custom_(?:command|target)\s*\(', text):
        depth: int = 1
        index: int = match.end()
        while index < len(text) and depth:
            depth += {'(': 1, ')': -1}.get(text[index], 0)
            index += 1
        found.append(text[match.end():index - 1])
    return found


class HostToolTests(unittest.TestCase):
    def setUp(self) -> None:
        self.sources: list[Path] = [path for path in DEVKIT.rglob('*') if path.is_file()
                                    and (path.name == 'CMakeLists.txt' or path.suffix == '.cmake')
                                    and '.build' not in path.parts and 'templates' not in path.parts]

    def test_no_custom_command_runs_a_build_time_tool_by_its_target(self) -> None:
        offenders: list[str] = []
        path: Path
        for path in self.sources:
            arguments: str
            for arguments in custom_commands(path.read_text(encoding='utf-8')):
                tool: str
                for tool in BUILD_TIME_TOOLS:
                    if re.search(r'\b(COMMAND|DEPENDS)\s+' + re.escape(tool) + r'\b', arguments):
                        offenders.append(f'{path.relative_to(DEVKIT)}: {tool}')
        self.assertEqual(offenders, [], 'run these through gui_forms_host_tool_for')

    def test_the_tools_are_registered_and_resolved(self) -> None:
        text: str = (DEVKIT / 'pocket_reference/CMakeLists.txt').read_text(encoding='utf-8')
        tool: str
        for tool in BUILD_TIME_TOOLS:
            self.assertIn(f'gui_forms_add_host_tool({tool} {tool})', text)
            self.assertRegex(text, r'gui_forms_host_tool_for\(\w+ ' + re.escape(tool) + r'\)')

    def test_a_native_build_records_its_tools_and_a_cross_build_needs_the_mechanism(self) -> None:
        top: str = (DEVKIT / 'CMakeLists.txt').read_text(encoding='utf-8')
        self.assertIn('gui_forms_write_host_tools()', top)
        self.assertIn('if(CMAKE_CROSSCOMPILING AND NOT COMMAND gui_forms_host_tool_for)', top)


if __name__ == '__main__':
    unittest.main()
