#!/usr/bin/env python3
"""Extract CMake-porting audit data from Visual Studio .vcxproj files."""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path
from typing import Any
from xml.etree import ElementTree as ET


MSBUILD_NS = {"msb": "http://schemas.microsoft.com/developer/msbuild/2003"}
CONDITION_RE = re.compile(
    r"'\$\(Configuration\)\|\$\(Platform\)'\s*==\s*'([^']+)'"
)
ITEM_KINDS = {
    "ClCompile": "sources",
    "ClInclude": "headers",
    "ResourceCompile": "resources",
    "None": "none",
    "CustomBuild": "custom_build",
    "Image": "images",
    "Library": "libraries",
    "Text": "text",
    "Xml": "xml",
}
CL_FIELDS = (
    "AdditionalIncludeDirectories",
    "PreprocessorDefinitions",
    "UndefinePreprocessorDefinitions",
    "PrecompiledHeader",
    "PrecompiledHeaderFile",
    "EnableEnhancedInstructionSet",
    "ExceptionHandling",
    "AdditionalOptions",
    "LanguageStandard",
)
LINK_FIELDS = (
    "AdditionalDependencies",
    "AdditionalLibraryDirectories",
    "ImportLibrary",
    "SubSystem",
    "LargeAddressAware",
    "RandomizedBaseAddress",
    "GenerateDebugInformation",
    "LinkTimeCodeGeneration",
)
PROPERTY_FIELDS = (
    "ConfigurationType",
    "PlatformToolset",
    "CharacterSet",
    "WholeProgramOptimization",
    "PreferredToolArchitecture",
    "OutDir",
    "IntDir",
    "TargetName",
    "TargetExt",
)


def local_name(tag: str) -> str:
    return tag.rsplit("}", 1)[-1]


def text_of(element: ET.Element | None) -> str | None:
    if element is None or element.text is None:
        return None
    text = element.text.strip()
    return text if text else None


def split_msbuild_list(value: str | None) -> list[str]:
    if not value:
        return []
    return [part.strip() for part in value.split(";") if part.strip()]


def config_from_condition(condition: str | None) -> str:
    if not condition:
        return "<all>"
    match = CONDITION_RE.search(condition)
    return match.group(1) if match else condition


def read_fields(parent: ET.Element | None, fields: tuple[str, ...]) -> dict[str, Any]:
    if parent is None:
        return {}
    data: dict[str, Any] = {}
    for field in fields:
        value = text_of(parent.find(f"msb:{field}", MSBUILD_NS))
        if value is None:
            continue
        if field in {
            "AdditionalIncludeDirectories",
            "PreprocessorDefinitions",
            "UndefinePreprocessorDefinitions",
            "AdditionalDependencies",
            "AdditionalLibraryDirectories",
            "AdditionalOptions",
        }:
            data[field] = split_msbuild_list(value)
        else:
            data[field] = value
    return data


def read_child_metadata(item: ET.Element) -> dict[str, list[dict[str, str | None]]]:
    metadata: dict[str, list[dict[str, str | None]]] = {}
    for child in item:
        name = local_name(child.tag)
        value = text_of(child)
        condition = child.attrib.get("Condition")
        metadata.setdefault(name, []).append(
            {
                "condition": condition,
                "configuration": config_from_condition(condition),
                "value": value,
            }
        )
    return metadata


def extract_project(path: Path) -> dict[str, Any]:
    tree = ET.parse(path)
    root = tree.getroot()

    project: dict[str, Any] = {
        "path": path.as_posix(),
        "project_configurations": [],
        "globals": {},
        "imports": [],
        "property_groups": {},
        "item_definition_groups": {},
        "items": {name: [] for name in ITEM_KINDS.values()},
        "project_references": [],
    }

    for config in root.findall(".//msb:ProjectConfiguration", MSBUILD_NS):
        project["project_configurations"].append(
            {
                "include": config.attrib.get("Include"),
                "configuration": text_of(config.find("msb:Configuration", MSBUILD_NS)),
                "platform": text_of(config.find("msb:Platform", MSBUILD_NS)),
            }
        )

    globals_group = root.find("msb:PropertyGroup[@Label='Globals']", MSBUILD_NS)
    if globals_group is not None:
        for child in globals_group:
            project["globals"][local_name(child.tag)] = text_of(child)

    for child in root:
        if local_name(child.tag) == "Import":
            project["imports"].append(
                {
                    "project": child.attrib.get("Project"),
                    "condition": child.attrib.get("Condition"),
                    "configuration": config_from_condition(child.attrib.get("Condition")),
                    "label": child.attrib.get("Label"),
                }
            )
            continue
        if local_name(child.tag) != "ImportGroup":
            continue
        group_condition = child.attrib.get("Condition")
        for import_item in child.findall("msb:Import", MSBUILD_NS):
            condition = import_item.attrib.get("Condition") or group_condition
            project["imports"].append(
                {
                    "project": import_item.attrib.get("Project"),
                    "condition": condition,
                    "configuration": config_from_condition(condition),
                    "label": import_item.attrib.get("Label"),
                }
            )

    for group in root.findall("msb:PropertyGroup", MSBUILD_NS):
        condition = group.attrib.get("Condition")
        fields = read_fields(group, PROPERTY_FIELDS)
        if fields:
            project["property_groups"].setdefault(config_from_condition(condition), {}).update(
                fields
            )

    for group in root.findall("msb:ItemDefinitionGroup", MSBUILD_NS):
        condition = group.attrib.get("Condition")
        config = config_from_condition(condition)
        entry: dict[str, Any] = {}
        cl = group.find("msb:ClCompile", MSBUILD_NS)
        link = group.find("msb:Link", MSBUILD_NS)
        resource = group.find("msb:ResourceCompile", MSBUILD_NS)
        if cl is not None:
            entry["ClCompile"] = read_fields(cl, CL_FIELDS)
        if link is not None:
            entry["Link"] = read_fields(link, LINK_FIELDS)
        if resource is not None:
            entry["ResourceCompile"] = read_fields(
                resource, ("PreprocessorDefinitions", "AdditionalIncludeDirectories")
            )
        if entry:
            project["item_definition_groups"][config] = entry

    for group in root.findall("msb:ItemGroup", MSBUILD_NS):
        group_condition = group.attrib.get("Condition")
        for item in group:
            kind = ITEM_KINDS.get(local_name(item.tag))
            include = item.attrib.get("Include")
            condition = item.attrib.get("Condition") or group_condition
            if kind and include:
                project["items"][kind].append(
                    {
                        "include": include,
                        "condition": condition,
                        "configuration": config_from_condition(condition),
                        "metadata": read_child_metadata(item),
                    }
                )
                continue
            if local_name(item.tag) != "ProjectReference" or not include:
                continue
            project["project_references"].append(
                {
                    "include": include,
                    "condition": condition,
                    "configuration": config_from_condition(condition),
                    "project": text_of(item.find("msb:Project", MSBUILD_NS)),
                    "metadata": read_child_metadata(item),
                }
            )

    return project


def excluded_items(project: dict[str, Any]) -> list[dict[str, Any]]:
    excluded: list[dict[str, Any]] = []
    for kind, items in project["items"].items():
        for item in items:
            exclusions = item["metadata"].get("ExcludedFromBuild", [])
            if exclusions:
                excluded.append(
                    {
                        "kind": kind,
                        "include": item["include"],
                        "exclusions": exclusions,
                    }
                )
    return excluded


def pch_overrides(project: dict[str, Any]) -> list[dict[str, Any]]:
    overrides: list[dict[str, Any]] = []
    for kind, items in project["items"].items():
        for item in items:
            pch = item["metadata"].get("PrecompiledHeader", [])
            if pch:
                overrides.append({"kind": kind, "include": item["include"], "pch": pch})
    return overrides


def render_markdown(projects: list[dict[str, Any]]) -> str:
    lines: list[str] = ["# vcxproj Audit", ""]
    for project in projects:
        lines.extend(
            [
                f"## {Path(project['path']).name}",
                "",
                f"- path: `{project['path']}`",
                f"- guid: `{project['globals'].get('ProjectGuid', '')}`",
                f"- root namespace: `{project['globals'].get('RootNamespace', '')}`",
                f"- configurations: {len(project['project_configurations'])}",
                f"- sources: {len(project['items']['sources'])}",
                f"- headers: {len(project['items']['headers'])}",
                f"- resources: {len(project['items']['resources'])}",
                f"- custom build items: {len(project['items']['custom_build'])}",
                f"- image items: {len(project['items']['images'])}",
                f"- library items: {len(project['items']['libraries'])}",
                f"- imports: {len(project['imports'])}",
                f"- project references: {len(project['project_references'])}",
                f"- excluded item entries: {len(excluded_items(project))}",
                f"- PCH override entries: {len(pch_overrides(project))}",
                "",
            ]
        )

        if project["imports"]:
            lines.append("### Imports")
            lines.append("")
            for import_item in project["imports"]:
                condition = import_item.get("condition")
                prefix = f"`{config_from_condition(condition)}`: " if condition else ""
                lines.append(f"- {prefix}`{import_item.get('project')}`")
            lines.append("")

        target_names = {
            config: values.get("TargetName")
            for config, values in project["property_groups"].items()
            if values.get("TargetName")
        }
        if target_names:
            lines.append("### Target Names")
            lines.append("")
            for config, target_name in sorted(target_names.items()):
                lines.append(f"- `{config}`: `{target_name}`")
            lines.append("")

        lines.append("### Compile Definitions")
        lines.append("")
        for config, group in sorted(project["item_definition_groups"].items()):
            defs = group.get("ClCompile", {}).get("PreprocessorDefinitions", [])
            if defs:
                lines.append(f"- `{config}`: `{';'.join(defs)}`")
        lines.append("")

        lines.append("### Include Directories")
        lines.append("")
        for config, group in sorted(project["item_definition_groups"].items()):
            dirs = group.get("ClCompile", {}).get("AdditionalIncludeDirectories", [])
            if dirs:
                lines.append(f"- `{config}`: `{';'.join(dirs)}`")
        lines.append("")

        lines.append("### Link Libraries")
        lines.append("")
        any_links = False
        for config, group in sorted(project["item_definition_groups"].items()):
            libs = group.get("Link", {}).get("AdditionalDependencies", [])
            if libs:
                any_links = True
                lines.append(f"- `{config}`: `{';'.join(libs)}`")
        if not any_links:
            lines.append("- none")
        lines.append("")

        if project["project_references"]:
            lines.append("### Project References")
            lines.append("")
            for reference in project["project_references"]:
                config = reference.get("configuration")
                prefix = f"`{config}`: " if config and config != "<all>" else ""
                lines.append(
                    f"- {prefix}`{reference.get('include')}` -> `{reference.get('project')}`"
                )
            lines.append("")

        exclusions = excluded_items(project)
        if exclusions:
            lines.append("### Exclusions")
            lines.append("")
            for item in exclusions[:30]:
                configs = ", ".join(
                    f"{entry['configuration']}={entry['value']}"
                    for entry in item["exclusions"]
                )
                lines.append(f"- `{item['kind']}` `{item['include']}`: {configs}")
            if len(exclusions) > 30:
                lines.append(f"- ... {len(exclusions) - 30} more")
            lines.append("")

        overrides = pch_overrides(project)
        if overrides:
            lines.append("### PCH Overrides")
            lines.append("")
            for item in overrides[:30]:
                configs = ", ".join(
                    f"{entry['configuration']}={entry['value'] or '<empty>'}"
                    for entry in item["pch"]
                )
                lines.append(f"- `{item['kind']}` `{item['include']}`: {configs}")
            if len(overrides) > 30:
                lines.append(f"- ... {len(overrides) - 30} more")
            lines.append("")

    return "\n".join(lines)


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(
        description="Extract CMake-porting audit data from Visual Studio .vcxproj files."
    )
    parser.add_argument("projects", nargs="+", type=Path, help=".vcxproj files to audit")
    parser.add_argument(
        "--format",
        choices=("markdown", "json"),
        default="markdown",
        help="output format",
    )
    args = parser.parse_args(argv)

    projects = []
    for project_path in args.projects:
        if not project_path.exists():
            parser.error(f"project file does not exist: {project_path}")
        projects.append(extract_project(project_path))

    if args.format == "json":
        json.dump({"projects": projects}, sys.stdout, indent=2)
        sys.stdout.write("\n")
    else:
        sys.stdout.write(render_markdown(projects))
        sys.stdout.write("\n")

    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
