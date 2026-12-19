#!/usr/bin/env python3
"""Slice 3MF parts into one Bambu Lab plate with Bambu Studio's command-line slicer.

The G-code comes out the same as a slice from the Bambu Studio app with the same system presets.
The presets are resolved the way the app resolves them: each preset's `inherits` chain plus its
`include` templates. The X1 Carbon's start, end, layer-change, timelapse and filament-change G-code
live in those templates. A resolver that skips them gets the generic Marlin start code instead.

Every run then checks the result and stops with an error when something is off:
  - every G-code template in the output equals the one in the resolved printer preset, and the
    start G-code is not the generic default every printer preset starts from;
  - one plate, nothing outside the bed, the slicer reported success;
  - with --reference (a .gcode.3mf you sliced in the Bambu Studio app with the same printer), every
    printer setting matches it, apart from what the app records about the connected printer.
The command-line slicer leaves the printer model id empty; it is filled in from the printer
preset (BL-P001 for the X1 Carbon), as the app writes it.

Example (the fridge dock as printed, both parts on one textured PEI plate):

    python3 tools/slice.py hardware/enclosure/fridge-dock-front.3mf hardware/enclosure/fridge-dock-lid.3mf \\
        --place FrontPlate=69.6,128 --place BackLid=186.4,128 \\
        --set enable_support=0 \\
        --reference hardware/enclosure/puck-back-cover.gcode.3mf \\
        --out hardware/enclosure/fridge-dock.gcode.3mf

Inputs are 3MF files with meshes inline, as SolidCraft exports them. Objects keep their names.
Each object is placed with --place NAME=X,Y (its centre on the bed, mm). An object is laid flat at
Z 0 as modelled, so model it in its print orientation. A single object goes to the bed centre
unless placed. Every object prints with the first filament.
"""

import argparse
import io
import json
import os
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
import zipfile

BAMBU_APP = '/Applications/BambuStudio.app'
NS = 'http://schemas.microsoft.com/3dmanufacturing/core/2015/02'
TEMPLATE_KEYS = ('machine_start_gcode', 'machine_end_gcode', 'layer_change_gcode', 'before_layer_change_gcode',
                 'time_lapse_gcode', 'change_filament_gcode', 'machine_pause_gcode')
# Printer settings the app fills in from the connected printer or its own preferences; they don't
# change the G-code.
DEVICE_KEYS = {'extruder_ams_count', 'extruder_nozzle_slot', 'extruder_nozzle_stats', 'extruder_nozzle_stats_new',
               'host_type', 'printhost_authorization_type', 'printhost_ssl_ignore_revoke', 'print_host',
               'printer_nozzle_diameter_mode', 'multi_nozzle_diameter_mode', 'inherits_group',
               'different_settings_to_system', 'version', 'compatible_printers_condition'}
PRESET_META = {'inherits', 'include', 'instantiation', 'name', 'setting_id', 'from', 'type', 'filament_id',
               'base_id', 'description'}


class SliceError(Exception):
    pass


# ---------------------------------------------------------------- presets

class Presets:
    """System presets of one vendor, resolved as the Bambu Studio app resolves them."""

    def __init__(self, profiles_dir):
        self.dir = profiles_dir
        self.by_name = {}
        for kind in ('machine', 'process', 'filament'):
            for root, _, files in os.walk(os.path.join(profiles_dir, kind)):
                for f in files:
                    if not f.endswith('.json'):
                        continue
                    path = os.path.join(root, f)
                    try:
                        with open(path) as fh:
                            d = json.load(fh)
                    except (ValueError, OSError):
                        continue
                    self.by_name[(kind, d.get('name', f[:-5]))] = d

    def raw(self, kind, name):
        try:
            return self.by_name[(kind, name)]
        except KeyError:
            raise SliceError(f'no {kind} preset named "{name}" in {self.dir}')

    def resolve(self, kind, name):
        """Parent chain first, then each `include` template, then the preset's own keys."""
        d = self.raw(kind, name)
        out = self.resolve(kind, d['inherits']) if d.get('inherits') else {}
        for inc in d.get('include') or []:
            out.update({k: v for k, v in self.resolve(kind, inc).items() if k not in PRESET_META})
        out.update({k: v for k, v in d.items() if k not in ('inherits', 'include')})
        return out

    def flat_preset(self, kind, name, overrides):
        d = self.resolve(kind, name)
        d.update({'name': name, 'type': kind, 'from': 'system', 'instantiation': 'true'})
        d.pop('inherits', None)
        d.pop('include', None)
        d.update(overrides)
        return d

    def base_value(self, kind, name, key):
        """The key's value in the root of the preset's `inherits` chain (the vendor's generic default)."""
        d = self.raw(kind, name)
        while d.get('inherits'):
            d = self.raw(kind, d['inherits'])
        return d.get(key)

    def model_id(self, printer_model):
        path = os.path.join(self.dir, 'machine', printer_model + '.json')
        try:
            with open(path) as f:
                return json.load(f).get('model_id', '')
        except OSError:
            return ''


# ---------------------------------------------------------------- 3MF in

def read_objects(path):
    """[(name, <object> element)] of a 3MF whose meshes are inline."""
    with zipfile.ZipFile(path) as z:
        root = ET.fromstring(z.read('3D/3dmodel.model'))
    objs = []
    for o in root.iter(f'{{{NS}}}object'):
        if o.find(f'{{{NS}}}mesh') is None:
            raise SliceError(f'{path}: object {o.get("id")} has no inline mesh (components are not supported)')
        objs.append((o.get('name') or f'{os.path.basename(path)}#{o.get("id")}', o))
    if not objs:
        raise SliceError(f'{path}: no objects')
    return objs


def bbox(obj):
    xs, ys, zs = [], [], []
    for v in obj.iter(f'{{{NS}}}vertex'):
        xs.append(float(v.get('x')))
        ys.append(float(v.get('y')))
        zs.append(float(v.get('z')))
    return min(xs), max(xs), min(ys), max(ys), min(zs), max(zs)


def write_plate_3mf(objects, places, bed_centre, path):
    """One 3MF holding every object, each moved so its centre sits at its place and its bottom on Z 0."""
    ET.register_namespace('', NS)
    model = ET.Element(f'{{{NS}}}model', {'unit': 'millimeter', 'xml:lang': 'en-US'})
    resources = ET.SubElement(model, f'{{{NS}}}resources')
    build = ET.SubElement(model, f'{{{NS}}}build')
    for i, (name, obj) in enumerate(objects, start=1):
        x0, x1, y0, y1, z0, _ = bbox(obj)
        px, py = places.get(name, bed_centre)
        obj.set('id', str(i))
        obj.set('name', name)
        resources.append(obj)
        t = f'1 0 0 0 1 0 0 0 1 {px - (x0 + x1) / 2:.4f} {py - (y0 + y1) / 2:.4f} {-z0:.4f}'
        ET.SubElement(build, f'{{{NS}}}item', {'objectid': str(i), 'transform': t})
    body = ET.tostring(model, encoding='unicode')
    types = ('<?xml version="1.0" encoding="UTF-8"?>\n'
             '<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
             '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
             '<Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/>'
             '</Types>')
    rels = ('<?xml version="1.0" encoding="UTF-8"?>\n'
            '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
            '<Relationship Target="/3D/3dmodel.model" Id="rel0" '
            'Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>')
    with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED) as z:
        z.writestr('[Content_Types].xml', types)
        z.writestr('_rels/.rels', rels)
        z.writestr('3D/3dmodel.model', '<?xml version="1.0" encoding="UTF-8"?>\n' + body)


# ---------------------------------------------------------------- 3MF out

def read_member(path, name):
    with zipfile.ZipFile(path) as z:
        return z.read(name)


def project_settings(path):
    return json.loads(read_member(path, 'Metadata/project_settings.config'))


def set_printer_model_id(path, model_id):
    """Rewrite slice_info.config with the model id; every other member is copied unchanged."""
    tmp = path + '.tmp'
    with zipfile.ZipFile(path) as zin, zipfile.ZipFile(tmp, 'w') as zout:
        for info in zin.infolist():
            data = zin.read(info.filename)
            if info.filename == 'Metadata/slice_info.config':
                data = data.replace(b'<metadata key="printer_model_id" value=""/>',
                                    f'<metadata key="printer_model_id" value="{model_id}"/>'.encode())
            zout.writestr(info, data)
    os.replace(tmp, path)


def summary(path):
    with zipfile.ZipFile(path) as z:
        names = z.namelist()
        info = ET.fromstring(z.read('Metadata/slice_info.config'))
    plates = [p for p in info.iter('plate')]
    meta = {m.get('key'): m.get('value') for m in plates[0].iter('metadata')} if plates else {}
    gcodes = [n for n in names if n.startswith('Metadata/plate_') and n.endswith('.gcode')]
    return meta, gcodes


# ---------------------------------------------------------------- checks

def check(out_path, machine, generic_start, reference):
    problems = []
    got = project_settings(out_path)
    if generic_start and got.get('machine_start_gcode') == generic_start:
        problems.append('the start G-code is the generic default, not the printer\'s own')
    for k in TEMPLATE_KEYS:
        if k in machine and got.get(k) != machine[k]:
            problems.append(f'{k} in the output differs from the printer preset')
    meta, gcodes = summary(out_path)
    if len(gcodes) != 1:
        problems.append(f'{len(gcodes)} plates sliced, expected 1 (do the parts fit the bed?)')
    if meta.get('outside') != 'false':
        problems.append('part of the plate is outside the printable area')
    if reference:
        ref = project_settings(reference)
        if ref.get('printer_settings_id') != got.get('printer_settings_id'):
            problems.append(f'reference is for "{ref.get("printer_settings_id")}", not "{got.get("printer_settings_id")}"')
        else:
            for k in sorted(set(machine) - PRESET_META - DEVICE_KEYS):
                if k in ref and ref.get(k) != got.get(k):
                    problems.append(f'printer setting {k} differs from the reference '
                                    f'({json.dumps(ref.get(k))[:60]} vs {json.dumps(got.get(k))[:60]})')
    return problems, meta


# ---------------------------------------------------------------- main

def parse_place(s):
    name, _, xy = s.partition('=')
    try:
        x, y = (float(v) for v in xy.split(','))
    except ValueError:
        raise SliceError(f'--place {s}: expected NAME=X,Y')
    return name, (x, y)


def parse_filament(s):
    name, _, colour = s.rpartition(':')
    if not name or not colour.startswith('#'):
        return s, None
    return name, colour


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('inputs', nargs='+', help='3MF files with the parts')
    ap.add_argument('--out', required=True, help='the .gcode.3mf to write')
    ap.add_argument('--place', action='append', default=[], metavar='NAME=X,Y', help='centre of an object on the bed, mm')
    ap.add_argument('--printer', default='Bambu Lab X1 Carbon 0.4 nozzle')
    ap.add_argument('--process', default='0.12mm High Quality @BBL X1C')
    ap.add_argument('--filament', action='append', metavar='PRESET[:#RRGGBB]',
                    help='AMS filaments in slot order (default: Bambu PLA Matte @BBL X1C:#757575, '
                         'Bambu PLA Basic @BBL X1C:#FFFFFF); parts print with the first')
    ap.add_argument('--bed', default='Textured PEI Plate', help='curr_bed_type, e.g. "Textured PEI Plate", "Cool Plate"')
    ap.add_argument('--set', action='append', default=[], metavar='KEY=VALUE',
                    help='override a process setting (or a printer setting, if the printer preset has the key)')
    ap.add_argument('--reference', help='a .gcode.3mf sliced in the Bambu Studio app for the same printer')
    ap.add_argument('--bambu', default=BAMBU_APP, help=f'Bambu Studio app (default {BAMBU_APP})')
    ap.add_argument('--keep', action='store_true', help='keep the work folder and print its path')
    args = ap.parse_args()

    exe = os.path.join(args.bambu, 'Contents', 'MacOS', 'BambuStudio')
    profiles = os.path.join(args.bambu, 'Contents', 'Resources', 'profiles', 'BBL')
    if not os.path.exists(exe):
        raise SliceError(f'Bambu Studio not found at {args.bambu}')
    presets = Presets(profiles)

    machine = presets.flat_preset('machine', args.printer, {'curr_bed_type': args.bed})
    process = presets.flat_preset('process', args.process, {'curr_bed_type': args.bed})
    for kv in args.set:
        k, sep, v = kv.partition('=')
        if not sep:
            raise SliceError(f'--set {kv}: expected KEY=VALUE')
        (machine if k in machine and k not in process else process)[k] = v
    filaments = []
    for s in args.filament or ['Bambu PLA Matte @BBL X1C:#757575', 'Bambu PLA Basic @BBL X1C:#FFFFFF']:
        name, colour = parse_filament(s)
        filaments.append(presets.flat_preset('filament', name, {'filament_colour': [colour]} if colour else {}))
    for p in [process] + filaments:
        compat = p.get('compatible_printers') or []
        if compat and args.printer not in compat:
            raise SliceError(f'"{p["name"]}" is not made for "{args.printer}"')

    objects = [o for path in args.inputs for o in read_objects(path)]
    names = [n for n, _ in objects]
    if len(set(names)) != len(names):
        raise SliceError(f'object names repeat: {names}')
    places = dict(parse_place(s) for s in args.place)
    for n in places:
        if n not in names:
            raise SliceError(f'--place {n}: no such object (objects: {", ".join(names)})')
    if len(objects) > 1 and set(places) != set(names):
        raise SliceError(f'place every object with --place (objects: {", ".join(names)})')
    w, h = (float(v) for v in machine['printable_area'][2].split('x'))

    work = tempfile.mkdtemp(prefix='slice-')
    try:
        plate = os.path.join(work, 'plate.3mf')
        write_plate_3mf(objects, places, (w / 2, h / 2), plate)
        settings = []
        for i, d in enumerate([machine, process] + filaments):
            fn = os.path.join(work, f'preset{i}.json')
            with open(fn, 'w') as f:
                json.dump(d, f, indent=2)
            settings.append(fn)
        out_dir = os.path.join(work, 'out')
        os.mkdir(out_dir)
        cmd = [exe, '--debug', '2', '--arrange', '0', '--orient', '0', '--ensure-on-bed',
               '--load-settings', ';'.join(settings[:2]), '--load-filaments', ';'.join(settings[2:]),
               '--slice', '0', '--outputdir', out_dir, '--export-3mf', 'plate.gcode.3mf', plate]
        log = os.path.join(work, 'bambu.log')
        with open(log, 'w') as fh:
            rc = subprocess.run(cmd, stdout=fh, stderr=subprocess.STDOUT).returncode
        result_path = os.path.join(out_dir, 'result.json')
        result = json.load(open(result_path)) if os.path.exists(result_path) else {}
        sliced = os.path.join(out_dir, 'plate.gcode.3mf')
        if rc != 0 or result.get('return_code', -1) != 0 or not os.path.exists(sliced):
            tail = open(log).read()[-2000:]
            raise SliceError(f'Bambu Studio failed (exit {rc}, {result.get("error_string", "no result")}). '
                             f'Log tail:\n{tail}')

        model_id = presets.model_id(machine.get('printer_model', ''))
        if model_id:
            set_printer_model_id(sliced, model_id)
        generic_start = presets.base_value('machine', args.printer, 'machine_start_gcode')
        problems, meta = check(sliced, machine, generic_start, args.reference)
        if problems:
            raise SliceError('the slice failed its checks, nothing written:\n  - ' + '\n  - '.join(problems))
        os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
        shutil.copyfile(sliced, args.out)
        secs = int(meta.get('prediction', 0))
        print(f'{args.out}: {secs // 3600} h {secs % 3600 // 60:02d} min, {meta.get("weight")} g, '
              f'supports {"used" if meta.get("support_used") == "true" else "none"}, '
              f'printer id {meta.get("printer_model_id") or model_id}'
              + ('; printer settings match the reference' if args.reference else ''))
    finally:
        if args.keep:
            print(f'work folder: {work}', file=sys.stderr)
        else:
            shutil.rmtree(work, ignore_errors=True)


if __name__ == '__main__':
    try:
        main()
    except SliceError as e:
        sys.exit(f'slice.py: {e}')
