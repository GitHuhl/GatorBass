{
  # nix run github:GitHuhl/GatorBass            -- the standalone (PipeWire, ALSA fallback)
  # nix build github:GitHuhl/GatorBass#clap      -- result/lib/clap/gatorbass.clap
  description = "GatorBass: a physically modelled electric bass (standalone + CLAP)";

  # The exact nixpkgs tarball shell.nix pins.
  inputs.nixpkgs = {
    url = "https://releases.nixos.org/nixos/24.05/nixos-24.05.7376.b134951a4c9f/nixexprs.tar.xz";
    flake = false;
  };

  outputs = { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" ];
      lib = import "${nixpkgs}/lib";
      forAll = f: lib.genAttrs systems (system: f (import nixpkgs { inherit system; }));
      build = pkgs: what: pkgs.stdenv.mkDerivation {
        pname = "gatorbass" + (if what == "clap" then "-clap" else "");
        version = self.shortRev or self.dirtyShortRev or "dev";
        src = self;
        nativeBuildInputs = [ pkgs.pkg-config pkgs.python3 pkgs.cargo pkgs.rustc ];
        preBuild = "export CARGO_HOME=$TMPDIR/cargo"; # the DSP crate has no dependencies: nothing to fetch
        buildInputs = [ pkgs.alsa-lib pkgs.pipewire ];
        enableParallelBuilding = true;
        buildFlags = [ (if what == "clap" then "gatorbass.clap" else "gatorbass") ];
        doCheck = what == "standalone";
        checkPhase = "make test";
        installPhase = if what == "clap"
          then "install -Dm755 gatorbass.clap $out/lib/clap/gatorbass.clap"
          else "install -Dm755 gatorbass $out/bin/gatorbass; mkdir -p $out/share/gatorbass && cp -r presets $out/share/gatorbass/";
        meta = { mainProgram = "gatorbass"; platforms = systems; };
      };
    in {
      packages = forAll (pkgs: rec {
        standalone = build pkgs "standalone";
        clap = build pkgs "clap";
        default = standalone;
      });
      apps = forAll (pkgs: rec {
        gatorbass = { type = "app"; program = "${self.packages.${pkgs.system}.standalone}/bin/gatorbass"; };
        default = gatorbass;
      });
      devShells = forAll (pkgs: { default = import ./shell.nix { inherit pkgs; }; });
    };
}
