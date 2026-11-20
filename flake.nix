{
  description = "Midtown Madness 2 revival: tools to analyse, patch and run the game";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs = { self, nixpkgs }:
    let
      system = "x86_64-linux";
      pkgs = nixpkgs.legacyPackages.${system};
    in
    {
      devShells.${system}.default = pkgs.mkShell {
        packages = with pkgs; [
          # run the game
          wineWow64Packages.stable
          xvfb-run
          xdotool
          imagemagick

          # unpack and inspect the downloads
          p7zip
          binutils
          rizin
          ghidra
          xdelta

          # build 32-bit Windows DLLs (proxy/hook) from Linux
          pkgsCross.mingw32.buildPackages.gcc

          # Python tooling goes through uv
          uv
          python3
        ];
      };
    };
}
