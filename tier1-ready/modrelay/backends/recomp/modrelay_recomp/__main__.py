"""Command line of the ModRelay recompilation toolkit.

    python -m modrelay_recomp apply --patch DIR --game DIR --out DIR --integration FILE
                                    [--layout FILE.json] [--base NAME=ADDRESS ...] [--header FILE.h]
    python -m modrelay_recomp inspect --patch DIR
    python -m modrelay_recomp verify --patch DIR --game EXEFS [--layout FILE.json] [--base NAME=ADDRESS ...]
    python -m modrelay_recomp make-switch --elf F --nso F --main F --out DIR --mod-name N
                                          --profile mod.json [--module subsdk9]
"""
import argparse
import json
import sys
from pathlib import Path

from . import apply, c_header, patchfile, switch


def bases_from(args):
    bases = {}
    if args.layout:
        bases.update({k: patchfile.number(v) for k, v in json.loads(Path(args.layout).read_text()).items()})
    for item in args.base:
        name, _, address = item.partition('=')
        bases[name] = int(address, 0)
    return bases


def main(argv=None):
    parser = argparse.ArgumentParser(prog='modrelay_recomp', description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest='command', required=True)
    run = commands.add_parser('apply', help="apply a mod's patch to the game's files")
    run.add_argument('--patch', type=Path, required=True, help='folder holding modrelay-patch.json')
    run.add_argument('--game', type=Path, required=True, help='original exefs (Switch) or code.bin folder (3DS)')
    run.add_argument('--out', type=Path, required=True, help='folder for the patched files')
    run.add_argument('--integration', type=Path, required=True, help='JSON report for the recompiler')
    run.add_argument('--layout', help='JSON object: module name -> load address (Switch)')
    run.add_argument('--base', action='append', default=[], metavar='NAME=ADDRESS',
                     help='load address of one module (Switch), e.g. main=0x7000000000')
    run.add_argument('--header', type=Path, help='also write the report as a C header')
    show = commands.add_parser('inspect', help='summarize a patch')
    show.add_argument('--patch', type=Path, required=True)
    check = commands.add_parser('verify', help="run a Switch patch's hooks in Unicorn")
    check.add_argument('--patch', type=Path, required=True)
    check.add_argument('--game', type=Path, required=True, help='original exefs')
    check.add_argument('--layout')
    check.add_argument('--base', action='append', default=[], metavar='NAME=ADDRESS')
    make = commands.add_parser('make-switch', help='build a Switch patch from a recomp module build')
    for name in ('elf', 'nso', 'main', 'out', 'profile'):
        make.add_argument(f'--{name}', type=Path, required=True)
    make.add_argument('--mod-name', required=True)
    make.add_argument('--module', default='subsdk9')
    args = parser.parse_args(argv)
    try:
        if args.command == 'apply':
            integration = apply(args.patch, args.game, args.out, bases_from(args))
            args.integration.write_text(json.dumps(integration, indent=2) + '\n', encoding='utf-8')
            if args.header:
                args.header.write_text(c_header(integration), encoding='utf-8')
            print(f'Applied {integration["mod"]["name"]} to {args.out}')
        elif args.command == 'verify':
            from .verify import verify
            count = verify(args.patch, args.game, bases_from(args) or None)
            print(f'Verified {count} hooks in Unicorn: original path and callback')
        elif args.command == 'inspect':
            description = patchfile.load(args.patch)
            game = description['game']
            print(f'{description["mod"]["name"]} for {game["title_id"]} {game.get("version", "")} '
                  f'({description["platform"]})')
            for hook in description.get('hooks', []):
                print(f'  {hook["kind"]:<12} main+{hook["site"]:<10} expects {hook["original"]}')
            for item in description.get('files', []):
                print(f'  {item["format"]:<8} {item["file"]} -> {item["target"]}')
            print('  seeds: ' + ', '.join(f'{k} {len(v)}' for k, v in description['seeds'].items()))
            if description.get('svcs'):
                print('  svcs: ' + ' '.join(description['svcs']))
        else:
            profile = json.loads(args.profile.read_text(encoding='utf-8'))
            missing = [key for key in ('id', 'version', 'titleId', 'gameVersion') if not profile.get(key)]
            if missing:
                raise ValueError(f'{args.profile} has no {", ".join(missing)}')
            mod = {'name': args.mod_name, 'id': profile['id'], 'version': profile['version']}
            description = switch.make_patch(args.elf, args.nso, args.main, args.out, mod=mod,
                                            title_id=profile['titleId'], game_version=profile['gameVersion'],
                                            module_name=args.module)
            print(f'Recomp patch: {len(description["hooks"])} hooks -> {args.out}')
    except (ValueError, OSError) as error:
        sys.exit(f'modrelay_recomp: {error}')


if __name__ == '__main__':
    main()
