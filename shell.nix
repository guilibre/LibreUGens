{
  pkgs ? import <nixpkgs> { },
}:

let
  scFlake = builtins.getFlake "git+file:///home/gui/src/supercollider?submodules=1";
  supercollider = scFlake.packages.${pkgs.stdenv.hostPlatform.system}.default;
in

pkgs.mkShell {
  name = "libreugens";

  nativeBuildInputs = [
    pkgs.cmake
    pkgs.ninja
    pkgs.clang
    pkgs.pkg-config
    pkgs.perf
  ];

  buildInputs = [
    supercollider
  ];

  SC_SRC_PATH = "/home/gui/src/supercollider/include";

  shellHook = ''
    echo "LibreUGens dev shell"
    echo "SC_SRC_PATH = $SC_SRC_PATH"
    echo
    echo "To build and install into ~/.local/share/SuperCollider/Extensions:"
    echo "  cmake --preset default"
    echo "  cmake --build build"
    echo "  cmake --install build"
  '';
}
