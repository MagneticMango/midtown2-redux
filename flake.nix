{
  description = "Midtown 2 Redux: tools to analyse, patch and run the game";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs = { self, nixpkgs }:
    let
      system = "x86_64-linux";
      pkgs = nixpkgs.legacyPackages.${system};
    in
    {
      devShells.${system} = {
      default = pkgs.mkShell {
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

          # our own renderer (module vkr): GLSL -> SPIR-V at build time; the Vulkan headers
          # are header-only, so the 32-bit MinGW compiler can use them as they are
          glslang

          # where the processor's time goes in a running game (research 76): perf record -p <pid>
          perf
        ];
        VULKAN_HEADERS = "${pkgs.vulkan-headers}/include";
        # the Vulkan validation layer, for scripts/test.sh race -k Validation (not loaded otherwise)
        MM2_VK_LAYERS = "${pkgs.vulkan-validation-layers}/share/vulkan/explicit_layer.d";
      };
      # Renderer experiments only (tools/render_frame.py): `nix develop .#gfx`. Kept out
      # of the default shell because Blender is a large download.
      gfx = pkgs.mkShell { packages = [ pkgs.blender ]; };
      };
    };
}
