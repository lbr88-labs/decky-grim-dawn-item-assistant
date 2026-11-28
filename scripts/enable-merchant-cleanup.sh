#!/usr/bin/env bash
set -eu
script_dir=$(cd -- "$(dirname -- "$0")" && pwd)
unit_dir="${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user"
mkdir -p "$unit_dir"
cat > "$unit_dir/grim-dawn-merchant.service" <<EOF
[Unit]
Description=Evaluate carried gear on opening a Grim Dawn merchant
[Service]
ExecStart=/usr/bin/python3 "$script_dir/merchant_cleanup.py" --watch
Restart=on-failure
RestartSec=3
[Install]
WantedBy=default.target
EOF
systemctl --user daemon-reload
systemctl --user enable --now grim-dawn-merchant.service
