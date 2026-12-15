"""Tests for guard_unreal.py. Run: python -I .claude/hooks/test_guard_unreal.py [path/to/guard_unreal.py]"""
import json, os, subprocess, sys
script = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "guard_unreal.py")
T = "mcp__unreal-engine__unreal"
def ex(cap, tool, action, params=None, with_cap=True):
    ti = {"operation": "execute", "tool": tool, "action": action, "params": params or {}}
    if with_cap: ti["capability"] = cap
    return {"tool_name": T, "tool_input": ti}
def exc(cap, tool, action, params=None, with_cap=True):
    """Same as ex() plus a consent grant, as the server mints one per describe."""
    ev = ex(cap, tool, action, params, with_cap)
    ev["tool_input"]["consent"] = {"capability": cap or "x", "acknowledge": "explicit", "nonce": "N"}
    return ev
G = "/Game/Spooky_Spores/"
def GE(edit): return {"edit": edit, "blueprintPath": G + "UI/Widgets/WBP_X"}
def GB(ops): return {"edit": "batch", "blueprintPath": G + "UI/Widgets/WBP_X", "operations": ops}
def CI(setting, **kw): return {"setting": setting, **kw}
CASES = [
 # (profile, event, expected exit code, label)
 ("read", {"tool_name": T, "tool_input": {"operation": "search", "query": "x"}}, 0, "search ok"),
 ("read", {"tool_name": T, "tool_input": {"operation": "describe", "tool": "manage_blueprint", "action": "create"}}, 0, "describe ok"),
 ("read", {"tool_name": T, "tool_input": {"operation": "configure", "action": "x"}}, 2, "configure denied"),
 ("read", ex("asset.query_asset", "manage_asset", "query_asset"), 0, "read cap ok"),
 ("read", ex("system_control.execute_python", "system_control", "execute_python"), 2, "python denied"),
 ("read", ex("control_editor.set_camera", "control_editor", "set_camera"), 2, "set_camera (mislabelled read) denied"),
 ("read", ex("blueprint.create", "manage_blueprint", "create"), 2, "write cap denied under read"),
 ("read", ex(None, "manage_blueprint", "create", with_cap=False), 2, "write via tool/action only denied under read"),
 ("read", ex("asset.query_asset", "manage_blueprint", "create"), 2, "capability/tool mismatch denied"),
 ("read", ex("inspect.query_object", "inspect", "query_object", {"outputPath": "x.t3d"}), 2, "query_object outputPath denied"),
 ("read", ex("inspect.query_object", "inspect", "query_object", {"lookup": "list"}), 0, "query_object list ok"),
 ("read", ex("blueprint.inspect_graph", "manage_blueprint", "inspect_graph"), 0, "inspect_graph read ok"),
 ("read", ex(None, "manage_blueprint", "inspect_graph", with_cap=False), 0, "inspect_graph via tool/action only ok"),
 ("read", ex("blueprint.inspect_graph", "manage_blueprint", "edit_graph"), 2, "inspect_graph cannot be used as an alias of edit_graph"),
 ("read", ex("blueprint.edit_graph", "manage_blueprint", "edit_graph"), 2, "edit_graph denied under read"),
 ("write", ex("blueprint.create", "manage_blueprint", "create"), 0, "write cap ok"),
 ("write", ex(None, "manage_blueprint", "create", with_cap=False), 0, "write via tool/action ok"),
 ("write", ex("blueprint.edit_variable", "manage_blueprint", "edit_variable", {"edit": "add_variable"}), 2, "edit_variable add denied"),
 ("write", ex("blueprint.edit_variable", "manage_blueprint", "edit_variable", {"edit": "set_default"}), 0, "edit_variable set_default ok"),
 ("write", ex("blueprint.edit_variable", "manage_blueprint", "edit_variable"), 2, "edit_variable without edit denied"),
 ("write", ex("control_actor.edit_component", "control_actor", "edit_component", {"edit": "remove"}), 2, "edit_component remove denied"),
 ("write", ex("control_actor.edit_component", "control_actor", "edit_component", {"edit": "add"}), 0, "edit_component add ok"),
 ("write", ex("control_editor.save_all", "control_editor", "save_all"), 2, "save_all untargeted denied"),
 ("write", ex("control_editor.save_all", "control_editor", "save_all", {"assetPaths": []}), 2, "save_all empty denied"),
 ("write", ex("control_editor.save_all", "control_editor", "save_all", {"assetPaths": ["/Game/X"]}), 0, "save_all targeted ok"),
 ("write", ex("blueprint.edit_widget_blueprint", "manage_blueprint", "edit_widget_blueprint", {"edit": "create"}), 0, "widget structure ok"),
 # new reads
 ("read", ex("system_control.read_log", "system_control", "read_log", {"minVerbosity": "warning"}), 0, "read_log ok"),
 ("read", ex("system_control.validate_assets", "system_control", "validate_assets", {"path": "/Game/Spooky_Spores"}), 0, "validate_assets ok"),
 ("read", ex("inspect.get_blueprint_details", "inspect", "get_blueprint_details", {"blueprintPath": G + "X"}), 0, "get_blueprint_details ok"),
 # compile: folder audit only
 ("read", ex("blueprint.compile", "manage_blueprint", "compile", {"folder": "/Game/Spooky_Spores"}), 0, "compile folder audit ok"),
 ("write", ex("blueprint.compile", "manage_blueprint", "compile", {"folder": "/Game/Spooky_Spores/UI"}), 0, "compile folder ok under write"),
 ("read", ex("blueprint.compile", "manage_blueprint", "compile", {"blueprintPath": G + "BP_X"}), 2, "compile single blueprint denied"),
 ("read", ex("blueprint.compile", "manage_blueprint", "compile"), 2, "compile without folder denied"),
 ("read", ex("blueprint.compile", "manage_blueprint", "compile", {"folder": G, "saveAfterCompile": True}), 2, "compile saveAfterCompile denied"),
 ("read", ex("blueprint.compile", "manage_blueprint", "compile", {"folder": G, "blueprintPath": G + "BP_X"}), 2, "compile folder+blueprintPath denied"),
 ("read", ex("blueprint.compile", "manage_blueprint", "compile", {"folder": "/Game"}), 2, "compile whole /Game denied"),
 ("read", ex("blueprint.compile", "manage_blueprint", "compile", {"folder": "/Game/Spooky_SporesEvil"}), 2, "compile sibling folder with same prefix denied"),
 ("read", ex("blueprint.compile", "manage_blueprint", "compile", {"folder": "/Game/Spooky_Spores/../Fab"}), 2, "compile path traversal denied"),
 # edit_graph: wiring only, project Blueprints only
 ("write", ex("blueprint.edit_graph", "manage_blueprint", "edit_graph", GE("create_node")), 0, "edit_graph create_node ok"),
 ("write", ex(None, "manage_blueprint", "edit_graph", GE("connect_pins"), with_cap=False), 0, "edit_graph via tool/action ok"),
 ("write", ex("blueprint.edit_graph", "manage_blueprint", "edit_graph", GB([{"edit": "add_function"}, {"edit": "create_node", "nodeType": "Branch"}, {"edit": "connect_pins"}])), 0, "edit_graph batch ok"),
 ("write", ex("blueprint.edit_graph", "manage_blueprint", "edit_graph", GE("add_construction_script")), 2, "edit_graph construction script denied"),
 ("write", ex("blueprint.edit_graph", "manage_blueprint", "edit_graph", GE("delete_node")), 2, "edit_graph delete_node denied"),
 ("write", ex("blueprint.edit_graph", "manage_blueprint", "edit_graph", {"blueprintPath": G + "X"}), 2, "edit_graph without edit denied"),
 ("write", ex("blueprint.edit_graph", "manage_blueprint", "edit_graph", {"edit": "create_node"}), 2, "edit_graph without blueprintPath denied"),
 ("write", ex("blueprint.edit_graph", "manage_blueprint", "edit_graph", {"edit": "create_node", "blueprintPath": "/Game/Other/BP_X"}), 2, "edit_graph outside project denied"),
 ("write", ex("blueprint.edit_graph", "manage_blueprint", "edit_graph", {"edit": "create_node", "blueprintPath": G + "../Fab/BP_X"}), 2, "edit_graph path traversal denied"),
 ("write", ex("blueprint.edit_graph", "manage_blueprint", "edit_graph", {"edit": "create_node", "blueprintPath": G + "Maps/Lvl_Principal"}), 2, "edit_graph level blueprint denied"),
 ("write", ex("blueprint.edit_graph", "manage_blueprint", "edit_graph", {"edit": "create_node", "blueprintPath": G + "X", "actorName": "A"}), 2, "edit_graph actorName denied"),
 ("write", ex("blueprint.edit_graph", "manage_blueprint", "edit_graph", GB([])), 2, "edit_graph empty batch denied"),
 ("write", ex("blueprint.edit_graph", "manage_blueprint", "edit_graph", GB("nope")), 2, "edit_graph batch operations not a list denied"),
 ("write", ex("blueprint.edit_graph", "manage_blueprint", "edit_graph", GB([{"edit": "create_node"}, {"edit": "delete_node"}])), 2, "edit_graph batch with a forbidden step denied"),
 ("write", ex("blueprint.edit_graph", "manage_blueprint", "edit_graph", GB([{"edit": "batch"}])), 2, "edit_graph nested batch denied"),
 ("write", ex("blueprint.edit_graph", "manage_blueprint", "edit_graph", GB(["x"])), 2, "edit_graph batch step not an object denied"),
 ("write", ex("blueprint.edit_graph", "manage_blueprint", "edit_graph", GB([{"edit": "create_node", "blueprintPath": G + "Y"}])), 2, "edit_graph batch step retargeting denied"),
 ("write", ex("blueprint.edit_graph", "manage_blueprint", "edit_graph", GB([{"edit": "create_node", "actorName": "A"}])), 2, "edit_graph batch step actorName denied"),
 ("write", ex("blueprint.edit_graph", "manage_blueprint", "edit_graph", GB([{"edit": "create_node", "nodeType": "CallFunction", "memberName": "ExecuteConsoleCommand"}])), 2, "edit_graph console node in batch denied"),
 ("write", ex("blueprint.edit_graph", "manage_blueprint", "edit_graph", {"edit": "create_node", "blueprintPath": G + "X", "functionName": "QuitGame"}), 2, "edit_graph quit node denied"),
 ("write", ex("blueprint.edit_graph", "manage_blueprint", "edit_graph", {"edit": "create_node", "blueprintPath": G + "X", "memberName": "PrintString"}), 0, "edit_graph ordinary node ok"),
 # configure_input (Enhanced Input assets): creation and additive edits, inside the project only
 ("write", ex("manage_networking.configure_input", "manage_networking", "configure_input", CI("create_action", name="IA_X", path=G + "Core/Input/Actions")), 0, "configure_input create_action ok"),
 ("write", ex("manage_networking.configure_input", "manage_networking", "configure_input", CI("create_mapping_context", name="IMC_X", path=G + "Core/Input")), 0, "configure_input create_mapping_context ok"),
 ("write", ex("manage_networking.configure_input", "manage_networking", "configure_input", CI("map_action", contextPath=G + "Core/Input/IMC_X", actionPath=G + "Core/Input/Actions/IA_X", key="A")), 0, "configure_input map_action ok"),
 ("write", ex("manage_networking.configure_input", "manage_networking", "configure_input", CI("add_mapping", contextPath=G + "Core/Input/IMC_X", actionPath=G + "Core/Input/Actions/IA_X", key="A")), 0, "configure_input add_mapping ok"),
 ("write", ex("manage_networking.configure_input", "manage_networking", "configure_input", CI("set_trigger", actionPath=G + "Core/Input/Actions/IA_X", triggerType="Pressed")), 0, "configure_input set_trigger ok"),
 ("write", ex("manage_networking.configure_input", "manage_networking", "configure_input", CI("set_modifier", actionPath=G + "Core/Input/Actions/IA_X", modifierType="Scalar")), 0, "configure_input set_modifier ok"),
 ("write", ex(None, "manage_networking", "configure_input", CI("create_action", name="IA_X", path=G + "Core/Input/Actions"), with_cap=False), 0, "configure_input via tool/action only ok"),
 ("write", ex("manage_networking.configure_input", "manage_networking", "configure_input", CI("enable_mapping", contextPath=G + "Core/Input/IMC_X")), 2, "configure_input enable_mapping denied"),
 ("write", ex("manage_networking.configure_input", "manage_networking", "configure_input", CI("remove_mapping", contextPath=G + "Core/Input/IMC_X")), 2, "configure_input unknown setting denied"),
 ("write", ex("manage_networking.configure_input", "manage_networking", "configure_input"), 2, "configure_input without setting denied"),
 ("write", ex("manage_networking.configure_input", "manage_networking", "configure_input", CI("create_action", name="IA_X", path="/Game/Other")), 2, "configure_input path outside project denied"),
 ("write", ex("manage_networking.configure_input", "manage_networking", "configure_input", CI("create_action", name="IA_X", path=G + "../Fab")), 2, "configure_input path traversal denied"),
 ("write", ex("manage_networking.configure_input", "manage_networking", "configure_input", CI("create_action", name="IA_X", path="/Game/Spooky_SporesEvil")), 2, "configure_input sibling folder with same prefix denied"),
 ("write", ex("manage_networking.configure_input", "manage_networking", "configure_input", CI("create_action", name="IA_X", path=["x"])), 2, "configure_input path not a string denied"),
 ("write", ex("manage_networking.configure_input", "manage_networking", "configure_input", CI("map_action", contextPath="/Game/Other/IMC_X", actionPath=G + "Core/Input/Actions/IA_X", key="A")), 2, "configure_input contextPath outside project denied"),
 ("write", ex("manage_networking.configure_input", "manage_networking", "configure_input", CI("map_action", contextPath=G + "Core/Input/IMC_X", actionPath="/Game/Other/IA_X", key="A")), 2, "configure_input actionPath outside project denied"),
 ("write", ex("manage_networking.configure_input", "manage_networking", "configure_input", CI("set_trigger", actionPath=G + "../Fab/IA_X", triggerType="Pressed")), 2, "configure_input actionPath traversal denied"),
 ("read", ex("manage_networking.configure_input", "manage_networking", "configure_input", CI("create_action", name="IA_X", path=G + "Core/Input/Actions")), 2, "configure_input denied under read"),
 ("read", ex("manage_networking.get_input_info", "manage_networking", "get_input_info"), 0, "get_input_info read ok"),
 ("write", ex("manage_networking.get_input_info", "manage_networking", "get_input_info"), 0, "get_input_info ok under write"),
 ("read", ex("manage_networking.get_input_info", "manage_networking", "configure_input"), 2, "get_input_info cannot alias configure_input"),
 # material authoring and duplicate: allowed under write, with or without a consent grant
 ("write", exc("material.create_material", "manage_asset", "create_material"), 0, "create_material with consent ok"),
 ("write", exc("material.add_material_node", "manage_asset", "add_material_node", {"nodeKind": "batch"}), 0, "add_material_node with consent ok"),
 ("write", exc("material.compile_material", "manage_asset", "compile_material"), 0, "compile_material with consent ok"),
 ("write", exc("asset.duplicate", "manage_asset", "duplicate"), 0, "asset duplicate with consent ok"),
 ("write", ex("material.add_material_node", "manage_asset", "add_material_node"), 0, "add_material_node without consent ok"),
 ("write", ex(None, "manage_asset", "compile_material", with_cap=False), 0, "compile_material via tool/action only ok"),
 ("write", exc(None, "manage_asset", "add_material_node", with_cap=False), 0, "add_material_node via tool/action with consent ok"),
 # ... but never under the read profile, consent or not
 ("read", ex("material.add_material_node", "manage_asset", "add_material_node"), 2, "add_material_node denied under read"),
 ("read", ex("material.compile_material", "manage_asset", "compile_material"), 2, "compile_material denied under read"),
 ("read", exc("material.create_material", "manage_asset", "create_material"), 2, "create_material with consent denied under read"),
 ("read", exc("asset.duplicate", "manage_asset", "duplicate"), 2, "asset duplicate with consent denied under read"),
 # the consent exception stays narrow: any other capability with a grant is still denied
 ("write", exc("inspect.set_property", "inspect", "set_property"), 2, "consent on set_property still denied"),
 ("write", exc("blueprint.create", "manage_blueprint", "create"), 2, "consent on blueprint create still denied"),
 ("write", exc("material.create_material_instance", "manage_asset", "create_material_instance"), 2, "consent on create_material_instance still denied"),
 ("write", exc("material.set_material_parameter", "manage_asset", "set_material_parameter"), 2, "consent on set_material_parameter still denied"),
 ("write", exc("control_actor.spawn", "control_actor", "spawn"), 2, "consent on spawn still denied"),
 # an allowed capability id cannot be used as an alias of a different action
 ("write", ex("material.add_material_node", "manage_asset", "compile_material"), 2, "add_material_node cannot alias compile_material"),
 ("write", ex("material.compile_material", "manage_asset", "delete_node"), 2, "compile_material cannot alias material delete_node"),
 # neighbours stay outside the allowlist
 ("write", ex("material.delete_node", "manage_asset", "delete_node"), 2, "material delete_node still denied"),
 ("write", ex("material.connect_nodes", "manage_asset", "connect_nodes"), 2, "material connect_nodes still denied"),
] + [("write", ex(c, t, a), 2, c + " denied") for c, t, a in [
 ("system_control.execute_python", "system_control", "execute_python"),
 ("control_editor.console_command", "control_editor", "console_command"),
 ("system_control.console_command", "system_control", "console_command"),
 ("control_editor.call_editor_tool", "control_editor", "call_editor_tool"),
 ("control_editor.call_editor_tool_destructive", "control_editor", "call_editor_tool_destructive"),
 ("control_editor.play", "control_editor", "play"),
 ("system_control.run_build", "system_control", "run_build"),
 ("system_control.set_project_setting", "system_control", "set_project_setting"),
 ("asset.delete", "manage_asset", "delete"),
 ("control_actor.delete", "control_actor", "delete"),
 ("manage_effect.cleanup", "manage_effect", "cleanup"),
 ("blueprint.add_behaviour", "manage_blueprint", "add_behaviour"),
 ("blueprint.bind_widget", "manage_blueprint", "bind_widget"),
 ("blueprint.add_game_widget", "manage_blueprint", "add_game_widget"),
 ("manage_level_structure.edit_level_blueprint", "manage_level_structure", "edit_level_blueprint"),
 ("manage_level.create_level", "manage_level", "create_level"),
 ("manage_networking.remove_mapping", "manage_networking", "remove_mapping"),
 ("manage_networking.add_legacy_mapping", "manage_networking", "add_legacy_mapping"),
 ("manage_networking.remove_legacy_mapping", "manage_networking", "remove_legacy_mapping"),
 ("control_editor.simulate_input", "control_editor", "simulate_input"),
]]
def run(profile, stdin):
    return subprocess.run([sys.executable, "-I", script, profile], input=stdin, capture_output=True, text=True).returncode
bad = 0
for profile, ev, want, label in CASES:
    got = run(profile, json.dumps(ev))
    if got != want: bad += 1; print("FAIL", label, "want", want, "got", got)
for profile, stdin, want, label in [("read", "not json", 2, "garbage stdin denied"), ("bogus", "{}", 2, "unknown profile denied"),
                                    ("read", json.dumps({"tool_name": "Bash", "tool_input": {}}), 0, "other tool ignored"),
 ("read", json.dumps({"tool_name": T, "tool_input": {"operation": "execute", "capability": ["x"]}}), 2, "crash-inducing input denied (not exit 1)"),
 ("read", json.dumps({"tool_name": T, "tool_input": {"operation": ["x"]}}), 2, "unhashable operation denied (not exit 1)")]:
    got = run(profile, stdin)
    if got != want: bad += 1; print("FAIL", label, "want", want, "got", got)
n = len(CASES) + 5
print("%d/%d passed" % (n - bad, n)); sys.exit(1 if bad else 0)
