#!/usr/bin/env python3
"""Instantiate the most repeated class templates once, inside the module units.

Usage: common_templates.py <src/modules>

A template that a module unit instantiates is stored in its compiled module, so
the files that import it do not instantiate it again. The list comes from a
-ftime-trace build: class templates that cost the most time in repeats. Each
entry goes into the unit that holds the named header, behind XR_COMMON_TEMPLATES.
"""
import pathlib
import re
import sys

COND = 'COperatorConditionAbstract<unsigned int, bool>'
STATE = f'CConditionState<{COND}>'


def vec(t):
    return f'std::vector<{t}, xalloc<{t}>>'


UNITS = {
    'xrCore/xrstring.h': [vec('unsigned int'), vec('unsigned short'), vec('int'), vec('float'), vec('shared_str'),
                          vec('xr_string'), vec('_vector3<float>'), 'std::vector<unsigned int>',
                          'std::vector<std::byte>', 'std::vector<std::string>', 'xr_vector<unsigned int>',
                          'std::basic_string<char, std::char_traits<char>, xalloc<char>>',
                          'std::basic_string<char>', '_matrix<float>'],
    'xrEngine/xr_object.h': [vec('CObject*')],
    'xrGame/cover_point.h': [vec('CCoverPoint*')],
    # Without a default constructor only some members of the vector can be instantiated.
    'xrGame/operator_condition.h': [COND] + [f'{result} {vec(COND)}::{member}' for result, member in (
        ('void', f'push_back(const {COND}&)'), ('void', 'reserve(size_type)'),
        (vec(COND) + '&', f'operator=(const {vec(COND)}&)'), ('', f'vector(const {vec(COND)}&)'),
        ('', '~vector()'))],
    'xrGame/condition_state.h': [STATE],
    'xrGame/operator_abstract.h': [f'COperatorAbstract<{COND}, unsigned short>'],
    'xrGame/action_planner_inline.h': ['CActionBase<CScriptGameObject>', 'CPropertyEvaluator<CScriptGameObject>',
                                       'CActionPlanner<CScriptGameObject>'],
    'xrGame/action_planner_action_inline.h': ['CActionPlannerAction<CScriptGameObject>'],
    'xrGame/WeaponAmmo.h': [vec('CCartridge')],
    'xrGame/detail_path_manager_space.h': [vec('DetailPathManager::STravelPathPoint')],
    'xrGame/inventory_item.h': [vec('CInventoryItem*')],
    'xrGame/ui/UIWindow.h': [vec('CUIWindow*')],
    'xrEngine/PS_instance.h': [vec('CPS_Instance*')],
    'xrCDB/ISpatial.h': [vec('ISpatial*')],
    'xrSound/Sound.h': [vec('ref_sound')],
}


def main():
    root = pathlib.Path(sys.argv[1])
    left = dict(UNITS)
    for unit in sorted(root.glob('*.cppm')):
        text = re.sub(r'\n#ifdef XR_COMMON_TEMPLATES\n.*?#endif\n', '', unit.read_text(), flags=re.S)
        names = [t for header in list(left) if f'#include "{header}"' in text for t in left.pop(header)]
        if names:
            text += '\n#ifdef XR_COMMON_TEMPLATES\nextern "C++"\n{\n' + \
                    ''.join(f'template {name};\n' if name.endswith(')') else f'template class {name};\n' for name in names) + '}\n#endif\n'
        if text != unit.read_text():
            unit.write_text(text)
    if left:
        sys.exit(f'no module unit holds {", ".join(left)}')


if __name__ == '__main__':
    main()
