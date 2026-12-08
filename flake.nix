{
  description = "rgx8086: ripgrep-compatible in-process content search for 16-bit and 32-bit DOS";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixpkgs-unstable";
  };

  outputs = { self, nixpkgs }:
    let
      system = "x86_64-linux";
      pkgs = import nixpkgs {
        inherit system;
        config.allowUnfree = true;
      };
    in
    {
      devShells.${system}.default = pkgs.mkShell {
        packages = [
          pkgs.open-watcom-bin
          pkgs.emu2
          pkgs.dosbox
          pkgs.binutils
          pkgs.gnumake
          pkgs.python3
          pkgs.file
          pkgs.zip
        ];
      };
    };
}
