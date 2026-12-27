{
  description = "OLED-safe pure-black display curtain and sleep inhibitor for macOS and Linux/Steam Deck";

  inputs = {
    btrc.url = "github:btr-apps/btrc";
    nixpkgs.follows = "btrc/nixpkgs";
  };

  outputs = { self, btrc, nixpkgs }:
    let
      systems = [ "aarch64-darwin" "x86_64-darwin" "x86_64-linux" "aarch64-linux" ];
      eachSystem = fn: nixpkgs.lib.genAttrs systems (system: fn system nixpkgs.legacyPackages.${system});
      cleanSrc = pkgs: pkgs.lib.cleanSourceWith {
        src = self;
        filter = path: _type:
          let
            base = builtins.baseNameOf path;
          in
          base != ".git"
          && base != ".btrc-cache"
          && base != "build"
          && base != ".DS_Store"
          && !(pkgs.lib.hasPrefix "result" base)
          && !(pkgs.lib.hasSuffix ".o" base)
          && !(pkgs.lib.hasSuffix ".dSYM" base);
      };
    in {
      packages = eachSystem (system: pkgs: {
        night-curtain = (btrc.lib.buildPackage pkgs {
          name = "night-curtain";
          src = cleanSrc pkgs;
          programs = {
            night-curtain = "src/Main.btrc";
          };
          buildInputs = pkgs.lib.optionals pkgs.stdenv.hostPlatform.isLinux [ pkgs.libx11 pkgs.xorgproto ];
          linkPlan = true;
        }).overrideAttrs (old: {
          meta = (old.meta or { }) // {
            description = "OLED-safe pure-black display curtain and sleep inhibitor for macOS and Linux/Steam Deck";
            mainProgram = "night-curtain";
            platforms = systems;
          };
        });
        default = self.packages.${system}.night-curtain;
      });

      apps = eachSystem (system: _pkgs: {
        night-curtain = {
          type = "app";
          program = "${self.packages.${system}.night-curtain}/bin/night-curtain";
          meta.description = "OLED-safe pure-black display curtain and sleep inhibitor for macOS and Linux/Steam Deck";
        };
        default = self.apps.${system}.night-curtain;
      });

      checks = eachSystem (system: pkgs: let
        src = cleanSrc pkgs;
        unitSuite = btrc.lib.buildPackage pkgs {
          name = "night-curtain-tests";
          inherit src;
          programs = {
            test-night-curtain = "tests/TestNightCurtain.btrc";
          };
          linkPlan = true;
        };
      in {
        unit = pkgs.runCommand "night-curtain-unit-check" { } ''
          ${unitSuite}/bin/test-night-curtain
          mkdir -p "$out"
        '';
        format = pkgs.runCommand "night-curtain-format-check" {
          inherit src;
        } ''
          cd "$src"
          ${btrc.packages.${system}.btrc-format}/bin/btrc-format check src tests
          mkdir -p "$out"
        '';
        native-lint = pkgs.runCommand "night-curtain-native-lint" {
          inherit src;
          nativeBuildInputs = [ pkgs.pkg-config ]
            ++ pkgs.lib.optionals pkgs.stdenv.hostPlatform.isLinux [ pkgs.libx11 pkgs.xorgproto ];
        } (if pkgs.stdenv.hostPlatform.isDarwin then ''
          ${pkgs.stdenv.cc}/bin/cc -x objective-c -std=c11 -Wall -Wextra -Werror -pedantic-errors -I"$src/native" -c "$src/native/mac_curtain.m" -o /dev/null
          mkdir -p "$out"
        '' else ''
          ${pkgs.stdenv.cc}/bin/cc -x c -std=c11 -Wall -Wextra -Werror -pedantic-errors -I"$src/native" $(pkg-config --cflags x11) -c "$src/native/linux_input.c" -o /dev/null
          mkdir -p "$out"
        '');
        package = self.packages.${system}.night-curtain;
      });

      devShells = eachSystem (system: pkgs: {
        default = pkgs.mkShell {
          packages = [
            btrc.packages.${system}.btrc-build
            btrc.packages.${system}.btrcpy
            btrc.packages.${system}.btrc-native-plan
            btrc.packages.${system}.btrc-format
            pkgs.pkg-config
          ] ++ pkgs.lib.optionals pkgs.stdenv.hostPlatform.isLinux [ pkgs.libx11 pkgs.xorgproto ];
        };
      });
    };
}
