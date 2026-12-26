#!/bin/sh
# Builds the Telemetry libraries of this folder and puts them where they can stay: sh install.sh
#
# It needs Python 3.10 or newer and Qt 6.12, and says what is missing. It installs nothing else and
# changes no variable. With arguments it asks nothing: sh install.sh --to ~/Telemetry, and --help.
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd) || exit 1
if [ ! -f "$here/telemetry-ux/packaging/archive/install.py" ]; then
    echo '  The rest is not beside this file. Unpack the whole zip file into a folder first.'
    exit 1
fi
for python in python3 python3.14 python3.13 python3.12 python3.11 python3.10 python; do
    if "$python" -I -c 'import sys; sys.exit(sys.version_info < (3, 10))' >/dev/null 2>&1 </dev/null; then
        exec "$python" -I -B "$here/telemetry-ux/packaging/archive/install.py" "$@"
    fi
done
echo '  Python: not found. 3.10 or newer is enough. On Ubuntu and Debian: sudo apt install python3'
exit 1
