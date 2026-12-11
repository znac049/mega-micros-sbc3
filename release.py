#!/usr/bin/env python3

import argparse


def parse_args():
    parser = argparse.ArgumentParser(description="Example script taking host, user and dir.")
    parser.add_argument("--host", required=True, help="Hostname to connect to")
    parser.add_argument("--user", required=True, help="Username")
    parser.add_argument("--dir", required=True, dest="dirname", help="Directory name")
    return parser.parse_args()


def main():
    args = parse_args()
    print(f"Host: {args.host}")
    print(f"User: {args.user}")
    print(f"Dir:  {args.dirname}")


if __name__ == "__main__":
    main()
