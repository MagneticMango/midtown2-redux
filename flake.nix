{
  description = "Midtown 2 Redux: tools to analyse, patch and run the game";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs = { self, nixpkgs }:
    let
      system = "x86_64-linux";
      pkgs = nixpkgs.legacyPackages.${system};
      # What building the kit and the static tests that need no game files take: shared by
      # the default shell and the `ci` shell (GitHub's release build, .github/workflows/kit.yml)
      buildTools = with pkgs; [
        # build 32-bit Windows DLLs (proxy/hook) from Linux
        pkgsCross.mingw32.buildPackages.gcc
        # our own renderer (module vkr): GLSL -> SPIR-V at build time; the Vulkan headers
        # are header-only, so the 32-bit MinGW compiler can use them as they are
        glslang
        # the kit's zip
        p7zip
        # Python tooling goes through uv
        uv
        python3
        git
      ];
      vulkanHeaders = "${pkgs.vulkan-headers}/include";
    in
    {
      devShells.${system} = {
      default = pkgs.mkShell {
        packages = buildTools ++ (with pkgs; [
          # run the game
          wineWow64Packages.stable
          xvfb-run
          xdotool
          imagemagick

          # inspect the downloads
          binutils
          rizin
          ghidra
          xdelta

          # where the processor's time goes in a running game (research 76): perf record -p <pid>
          perf
        ]);
        VULKAN_HEADERS = vulkanHeaders;
        # the Vulkan validation layer, for scripts/test.sh race -k Validation (not loaded otherwise)
        MM2_VK_LAYERS = "${pkgs.vulkan-validation-layers}/share/vulkan/explicit_layer.d";
      };
      # The build and the static level only, without Wine or Ghidra: `nix develop .#ci`
      ci = pkgs.mkShell {
        packages = buildTools;
        VULKAN_HEADERS = vulkanHeaders;
      };
      # Renderer experiments only (tools/render_frame.py): `nix develop .#gfx`. Kept out
      # of the default shell because Blender is a large download.
      gfx = pkgs.mkShell { packages = [ pkgs.blender ]; };
      };
    };
}
