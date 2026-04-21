#!/usr/bin/env python3
"""
mkPJRFS - PJRFS image packer/unpacker CLI tool.

Usage:
    python mkPJRFS.py pack   <src_dir>   <output.bin>
    python mkPJRFS.py unpack <input.bin> <output_dir>
"""

import argparse
import sys
import os


def cmd_pack(args: argparse.Namespace) -> None:
    from packer import pack
    pack(args.src_dir, args.output)


def cmd_unpack(args: argparse.Namespace) -> None:
    try:
        from unpacker import unpack
    except ImportError:
        print("ERROR: unpack command not yet implemented.", file=sys.stderr)
        sys.exit(1)
    unpack(args.input, args.output_dir)


def main() -> None:
    parser = argparse.ArgumentParser(
        prog='mkPJRFS',
        description='PJRFS image packer/unpacker',
    )
    subparsers = parser.add_subparsers(dest='command', metavar='COMMAND')
    subparsers.required = True

    # pack sub-command
    pack_parser = subparsers.add_parser(
        'pack',
        help='Pack a directory into a PJRFS image',
    )
    pack_parser.add_argument('src_dir', help='Source directory to pack')
    pack_parser.add_argument('output', help='Output image file path')
    pack_parser.set_defaults(func=cmd_pack)

    # unpack sub-command
    unpack_parser = subparsers.add_parser(
        'unpack',
        help='Unpack a PJRFS image into a directory',
    )
    unpack_parser.add_argument('input', help='Input PJRFS image file')
    unpack_parser.add_argument('output_dir', help='Output directory path')
    unpack_parser.set_defaults(func=cmd_unpack)

    args = parser.parse_args()
    args.func(args)


if __name__ == '__main__':
    # Ensure the tools directory is on the path so sibling modules are importable
    tools_dir = os.path.dirname(os.path.abspath(__file__))
    if tools_dir not in sys.path:
        sys.path.insert(0, tools_dir)
    main()
