# shell.nix — legacy nix-shell entry point (delegates to flake devShell)
# Usage:  nix-shell
#         nix-shell --run "make"
{ pkgs ? import <nixpkgs> {} }:

pkgs.mkShell {
  name = "bcstm-to-wav-dev";

  packages = [
    pkgs.gcc
    pkgs.gnumake
    pkgs.vgmstream   # provides vgmstream-cli on PATH
    pkgs.gdb
    pkgs.valgrind
  ];

  shellHook = ''
    echo "bcstm-to-wav dev shell"
    echo "  make          — build"
    echo "  make clean    — clean"
    echo "  make install  — install to /usr/local/bin"
  '';
}
