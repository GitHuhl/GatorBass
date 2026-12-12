# Development shell: `nix-shell`, then `make` and `make test`. Pinned to the same nixpkgs
# release as flake.nix, so builds and test fingerprints are reproducible on every machine.
{ pkgs ? import (builtins.fetchTarball {
    url = "https://releases.nixos.org/nixos/24.05/nixos-24.05.7376.b134951a4c9f/nixexprs.tar.xz";
    sha256 = "1f8j7fh0nl4qmqlxn6lis8zf7dnckm6jri4rwmj0qm1qivhr58lv";
  }) {} }:
pkgs.mkShell {
  nativeBuildInputs = [ pkgs.pkg-config pkgs.gnumake pkgs.python3 pkgs.cargo pkgs.rustc ];
  buildInputs = [ pkgs.alsa-lib pkgs.pipewire ];
}
