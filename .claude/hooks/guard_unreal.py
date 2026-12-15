#!/usr/bin/env python3
"""PreToolUse guard for the Unreal MCP server (single tool `unreal`).

Usage (from a sub-agent frontmatter hook): guard_unreal.py <profile>
  read  : read-only capabilities (bp-integration-planner, editor-verifier)
  write : read + the editor writes a checklist may need (bp-integrator), including
          node deletion narrowed by check_delete_node; a consent grant is allowed only for the
          capabilities listed in CONSENT_ALLOWED

Why this exists: the server exposes ONE tool, so the `tools:` allowlist can no
longer separate reads from writes. The server's own `effect` label is not
reliable either (set_camera and set_viewport_resolution are labelled "read"),
so we allowlist capability ids explicitly.

Fail closed: anything unparsable or unknown is denied (exit code 2, reason on
stderr). This is a fine filter on top of the agent's `tools:` list, not a
security boundary.
"""
import json
import sys

TOOL_NAME = "mcp__unreal-engine__unreal"

# capability id -> (parent tool, action), as returned by the server's catalog.
READ = {
    "system_control.get_project_settings": ("system_control", "get_project_settings"),
    "system_control.screenshot": ("system_control", "screenshot"),
    "inspect.get_editor_state": ("inspect", "get_editor_state"),
    "inspect.query_object": ("inspect", "query_object"),
    "inspect.get_components": ("inspect", "get_components"),
    "inspect.find_by_class": ("inspect", "find_by_class"),
    "asset.query_asset": ("manage_asset", "query_asset"),
    "asset.inspect_asset": ("manage_asset", "inspect_asset"),
    "material.get_material_info": ("manage_asset", "get_material_info"),
    "control_actor.list": ("control_actor", "list"),
    "control_actor.find": ("control_actor", "find"),
    "control_actor.find_by_tag": ("control_actor", "find_by_tag"),
    "control_actor.get_components": ("control_actor", "get_components"),
    "control_actor.get_transform": ("control_actor", "get_transform"),
    "blueprint.get_blueprint": ("manage_blueprint", "get_blueprint"),
    "blueprint.get_widget_info": ("manage_blueprint", "get_widget_info"),
    # Reads the wiring and pin values of a graph (get_blueprint only lists nodes).
    # Contract read: no parameter writes a file.
    "blueprint.inspect_graph": ("manage_blueprint", "inspect_graph"),
    # CDO defaults, variables, components, compile status, without spawning.
    "inspect.get_blueprint_details": ("inspect", "get_blueprint_details"),
    # Editor, build (UBT), Live Coding or previous-run log lines.
    "system_control.read_log": ("system_control", "read_log"),
    "system_control.validate_assets": ("system_control", "validate_assets"),
    # Key mappings of an Input Mapping Context, or the settings of an Input Action.
    "manage_networking.get_input_info": ("manage_networking", "get_input_info"),
    # Labelled "write" by the server, allowed here ONLY as a folder audit
    # (see REQUIRED_PARAMS / FORBIDDEN_PARAMS): it leaves packages as they were.
    "blueprint.compile": ("manage_blueprint", "compile"),
}

WRITE = {
    "asset.create_folder": ("manage_asset", "create_folder"),
    "asset.duplicate": ("manage_asset", "duplicate"),
    "asset.import": ("manage_asset", "import"),
    "blueprint.create": ("manage_blueprint", "create"),
    "blueprint.edit_scs": ("manage_blueprint", "edit_scs"),
    "blueprint.edit_variable": ("manage_blueprint", "edit_variable"),
    # Graph wiring (events, functions, nodes, pins). Constrained by check_edit_graph.
    "blueprint.edit_graph": ("manage_blueprint", "edit_graph"),
    # Destructive (needs a consent grant). Narrowed by check_delete_node: whole nodes of one
    # named graph of a project Blueprint; the agent protocol limits it to unused nodes.
    "blueprint.delete_node": ("manage_blueprint", "delete_node"),
    # Widget STRUCTURE only. bind_widget (creates functions) and add_game_widget
    # (prebuilt HUD pieces, content unknown) are deliberately absent.
    "blueprint.edit_widget_blueprint": ("manage_blueprint", "edit_widget_blueprint"),
    "blueprint.add_panel_widget": ("manage_blueprint", "add_panel_widget"),
    "blueprint.add_content_widget": ("manage_blueprint", "add_content_widget"),
    "blueprint.set_widget_layout": ("manage_blueprint", "set_widget_layout"),
    "blueprint.duplicate_widget": ("manage_blueprint", "duplicate_widget"),
    "inspect.set_property": ("inspect", "set_property"),
    "inspect.set_component_property": ("inspect", "set_component_property"),
    "control_actor.edit_component": ("control_actor", "edit_component"),
    "control_actor.set_blueprint_variables": ("control_actor", "set_blueprint_variables"),
    "control_actor.spawn": ("control_actor", "spawn"),
    "control_actor.set_transform": ("control_actor", "set_transform"),
    "control_actor.set_material": ("control_actor", "set_material"),
    "material.create_material": ("manage_asset", "create_material"),
    # Material graph authoring (nodes, wires, material properties) and recompile. Both carry
    # a consent grant (see CONSENT_ALLOWED).
    "material.add_material_node": ("manage_asset", "add_material_node"),
    "material.compile_material": ("manage_asset", "compile_material"),
    "material.create_material_instance": ("manage_asset", "create_material_instance"),
    "material.set_material_parameter": ("manage_asset", "set_material_parameter"),
    "control_editor.save_all": ("control_editor", "save_all"),
    # Enhanced Input assets: actions, mapping contexts, key mappings, triggers, modifiers.
    # Narrowed by ENUM_CONSTRAINTS and check_input_paths: creation and additive edits only.
    "manage_networking.configure_input": ("manage_networking", "configure_input"),
}

# capability id -> (param, allowed values): narrows a wide capability.
ENUM_CONSTRAINTS = {
    "blueprint.edit_variable": ("edit", {"set_default"}),
    "control_actor.edit_component": ("edit", {"add", "set_property", "set_properties"}),
    # enable_mapping (runtime activation of a context) is not needed by an integration.
    # Removing a mapping is a separate capability (remove_mapping), absent from the lists.
    "manage_networking.configure_input": ("setting", {"create_action", "create_mapping_context",
                                                      "add_mapping", "map_action",
                                                      "set_trigger", "set_modifier"}),
}

# capability id -> params that must be present and non-empty.
REQUIRED_PARAMS = {
    "control_editor.save_all": ["assetPaths"],  # targeted save only
}

# capability id -> params that must be absent (they make a read write a file).
FORBIDDEN_PARAMS = {
    "inspect.query_object": ["outputPath"],
    "blueprint.compile": ["blueprintPath", "saveAfterCompile"],
}

# Graph editing (blueprint.edit_graph). Only wiring-style edits; node deletion,
# link breaking and the Construction Script are not in the list on purpose.
GRAPH_PATH_PREFIX = "/Game/Spooky_Spores/"
GRAPH_EDITS = {"batch", "create_node", "add_node", "connect_pins", "set_pin_default_value",
               "set_node_property", "arrange_nodes", "create_reroute_node",
               "create_struct_make_break_nodes"}
BATCH_EDITS = (GRAPH_EDITS - {"batch"}) | {"add_variable", "add_function", "add_event",
                                           "add_event_dispatcher"}
# Nodes that would run a console command or quit the game when the graph runs.
DENIED_MEMBERS = {"executeconsolecommand", "consolecommand", "quitgame"}
# capability id -> param holding a /Game path that must stay under the prefix
# (also makes it mandatory: compile needs `folder`, edit_graph needs `blueprintPath`).
PATH_PARAMS = {"blueprint.edit_graph": "blueprintPath", "blueprint.compile": "folder",
               "blueprint.delete_node": "blueprintPath"}
# The only capabilities that may carry a consent grant (the server mints one per describe).
# The material and duplicate entries were added at the request of the project owner so that an
# integration can create a material, build its graph, compile it and duplicate DataAssets.
CONSENT_ALLOWED = {"blueprint.delete_node", "asset.duplicate", "material.create_material",
                   "material.add_material_node", "material.compile_material"}
# Upper bound of nodes in one delete_node call (a cleanup, not a graph wipe).
DELETE_MAX_NODES = 60


def deny(reason):
    sys.stderr.write("guard_unreal: " + reason + "\n")
    sys.exit(2)


# configure_input: every asset path it carries must stay inside the project folder.
INPUT_PATH_KEYS = ("path", "contextPath", "actionPath")


def check_input_paths(params):
    for key in INPUT_PATH_KEYS:
        if key not in params:
            continue
        path = params[key]
        if (not isinstance(path, str) or ".." in path
                or not (path == GRAPH_PATH_PREFIX.rstrip("/") or path.startswith(GRAPH_PATH_PREFIX))):
            deny("manage_networking.configure_input: %r must be a path under %s (got %r)"
                 % (key, GRAPH_PATH_PREFIX, path))


def check_edit_graph(params):
    """edit_graph is a wide capability: narrow it to graph wiring on project Blueprints."""
    edit = params.get("edit")
    if edit not in GRAPH_EDITS:
        deny("blueprint.edit_graph: edit %r is not allowed (allowed: %s)" % (edit, sorted(GRAPH_EDITS)))
    path = params.get("blueprintPath")
    if "/Maps/" in str(path):
        deny("blueprint.edit_graph: a level Blueprint (%r) is excluded" % path)
    if "actorName" in params:
        deny("blueprint.edit_graph: actorName targets a level Blueprint, which is excluded")
    steps = [params]
    if edit == "batch":
        ops = params.get("operations")
        if not isinstance(ops, list) or not ops:
            deny("blueprint.edit_graph: batch needs a non-empty 'operations' list")
        for i, op in enumerate(ops):
            if not isinstance(op, dict) or op.get("edit") not in BATCH_EDITS:
                deny("blueprint.edit_graph: batch step %d has an edit that is not allowed (allowed: %s)"
                     % (i, sorted(BATCH_EDITS)))
            for key in ("blueprintPath", "actorName"):
                if key in op:
                    deny("blueprint.edit_graph: batch step %d must not set %r" % (i, key))
        steps += ops
    for step in steps:
        for key in ("memberName", "functionName"):
            if str(step.get(key, "")).lower() in DENIED_MEMBERS:
                deny("blueprint.edit_graph: node %r is excluded (console command or quit)" % step.get(key))


def check_delete_node(params):
    """delete_node: whole nodes of one named graph of a project Blueprint, nothing else.

    The hook cannot know whether a node is unused: the integrator protocol requires the
    ids to come from inspect_graph's unused nodes and from the checklist step."""
    if params.get("deleteScope", "node") != "node":
        deny("blueprint.delete_node: only deleteScope 'node' is allowed (pin_links is excluded)")
    if "pinName" in params:
        deny("blueprint.delete_node: pinName is not allowed")
    if "/Maps/" in str(params.get("blueprintPath")):
        deny("blueprint.delete_node: a level Blueprint is excluded")
    graph = params.get("graphName")
    if not isinstance(graph, str) or not graph.strip():
        deny("blueprint.delete_node: graphName is required")
    if "construction" in graph.lower():
        deny("blueprint.delete_node: the Construction Script is excluded")
    given = [key for key in ("nodeId", "nodeGuid", "nodeIds") if params.get(key)]
    if len(given) != 1:
        deny("blueprint.delete_node: give exactly one of nodeId, nodeGuid, nodeIds")
    ids = params["nodeIds"] if given[0] == "nodeIds" else [params[given[0]]]
    if (not isinstance(ids, list) or len(ids) > DELETE_MAX_NODES
            or not all(isinstance(i, str) and i.strip() for i in ids)):
        deny("blueprint.delete_node: ids must be 1 to %d non-empty strings" % DELETE_MAX_NODES)


def main():
    profile = sys.argv[1] if len(sys.argv) > 1 else ""
    if profile == "read":
        allowed = dict(READ)
    elif profile == "write":
        allowed = {**READ, **WRITE}
    else:
        deny("unknown profile %r (expected 'read' or 'write')" % profile)

    try:
        event = json.load(sys.stdin)
    except Exception as exc:
        deny("cannot parse hook input: %s" % exc)

    if event.get("tool_name") != TOOL_NAME:
        return  # not our tool, nothing to guard

    tool_input = event.get("tool_input")
    if not isinstance(tool_input, dict):
        deny("tool_input missing or not an object")

    operation = tool_input.get("operation")
    if operation in ("search", "describe"):
        return  # discovery has no effect on the editor
    if operation != "execute":
        deny("operation %r is not allowed (configure would change which tool "
             "groups the server exposes)" % operation)

    capability = tool_input.get("capability")
    tool = tool_input.get("tool")
    action = tool_input.get("action")

    if capability:
        entry = allowed.get(capability)
        if entry is None:
            deny("capability %r is not in the %r allowlist" % (capability, profile))
        if (tool and tool != entry[0]) or (action and action != entry[1]):
            deny("tool/action %s/%s does not match capability %r" % (tool, action, capability))
    else:
        capability = next((c for c, pair in allowed.items() if pair == (tool, action)), None)
        if capability is None:
            deny("%s/%s is not in the %r allowlist" % (tool, action, profile))

    if "consent" in tool_input and capability not in CONSENT_ALLOWED:
        deny("%s: a consent grant is not allowed for this capability" % capability)

    params = tool_input.get("params")
    if params is None:
        params = {}
    if not isinstance(params, dict):
        deny("params is not an object")

    if capability in ENUM_CONSTRAINTS:
        name, values = ENUM_CONSTRAINTS[capability]
        if params.get(name) not in values:
            deny("%s requires %s in %s (got %r)" % (capability, name, sorted(values), params.get(name)))
    for name in REQUIRED_PARAMS.get(capability, []):
        if not params.get(name):
            deny("%s requires a non-empty %r" % (capability, name))
    for name in FORBIDDEN_PARAMS.get(capability, []):
        if name in params:
            deny("%s must not be called with %r" % (capability, name))
    if capability in PATH_PARAMS:
        path = params.get(PATH_PARAMS[capability])
        if (not isinstance(path, str) or ".." in path
                or not (path == GRAPH_PATH_PREFIX.rstrip("/") or path.startswith(GRAPH_PATH_PREFIX))):
            deny("%s: %r must be a path under %s (got %r)"
                 % (capability, PATH_PARAMS[capability], GRAPH_PATH_PREFIX, path))
    if capability == "blueprint.edit_graph":
        check_edit_graph(params)
    if capability == "blueprint.delete_node":
        check_delete_node(params)
    if capability == "manage_networking.configure_input":
        check_input_paths(params)


if __name__ == "__main__":
    # An uncaught exception exits with code 1, which Claude Code treats as a
    # NON-blocking error (the call would go through). Only exit code 2 blocks,
    # so any crash must be turned into a denial.
    try:
        main()
    except SystemExit:
        raise
    except BaseException as exc:
        deny("unexpected error (%s: %s)" % (type(exc).__name__, exc))
