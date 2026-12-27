{
  description = "OLED-safe pure-black display curtain and sleep inhibitor for macOS and Linux/Steam Deck";

  inputs = {
    btrc.url = "github:btr-apps/btrc";
    nixpkgs.follows = "btrc/nixpkgs";
    nixpkgs-darwin.follows = "btrc/nixpkgs-darwin";
  };

  outputs = { self, btrc, nixpkgs, nixpkgs-darwin }:
    let
      systems = [ "aarch64-darwin" "x86_64-linux" "aarch64-linux" ];
      pkgsFor = system:
        (if nixpkgs.lib.hasSuffix "-darwin" system then nixpkgs-darwin else nixpkgs).legacyPackages.${system};
      eachSystem = fn: nixpkgs.lib.genAttrs systems (system: fn system (pkgsFor system));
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
      platformBuildInputs = pkgs:
        pkgs.lib.optionals pkgs.stdenv.hostPlatform.isLinux [ pkgs.libx11 pkgs.xorgproto ]
        ++ pkgs.lib.optionals pkgs.stdenv.hostPlatform.isDarwin [ pkgs.apple-sdk_26 ];
    in {
      packages = eachSystem (system: pkgs: {
        night-curtain = (btrc.lib.buildPackage pkgs {
          name = "night-curtain";
          src = cleanSrc pkgs;
          package = ".";
          binName = "night-curtain";
          buildInputs = platformBuildInputs pkgs;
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
          package = "tests";
          binName = "night-curtain-tests";
          buildInputs = platformBuildInputs pkgs;
        };
      in {
        unit = pkgs.runCommand "night-curtain-unit-check" { } ''
          BTRC_GUI_BACKGROUND=1 ${unitSuite}/bin/night-curtain-tests
          touch "$out"
        '';
        self-test = pkgs.runCommand "night-curtain-self-test" { } ''
          BTRC_GUI_BACKGROUND=1 ${self.packages.${system}.night-curtain}/bin/night-curtain --self-test
          touch "$out"
        '';
        format = pkgs.runCommand "night-curtain-format-check" {
          inherit src;
        } ''
          export HOME="$TMPDIR"
          cd "$src"
          ${btrc.packages.${system}.btrc-format}/bin/btrc-format --check *.btrc tests/*.btrc
          touch "$out"
        '';
        native-lint = pkgs.runCommand "night-curtain-native-lint" {
          inherit src;
          nativeBuildInputs = [ pkgs.pkg-config ] ++ platformBuildInputs pkgs;
        } (if pkgs.stdenv.hostPlatform.isDarwin then ''
          ${pkgs.stdenv.cc}/bin/cc -x objective-c -std=c11 -Wall -Wextra -Werror -pedantic-errors -I"$src/native" -c "$src/native/mac_curtain.m" -o /dev/null
          ${pkgs.stdenv.cc}/bin/cc -x c -std=c11 -Wall -Wextra -Werror -pedantic-errors -I"$src/native" -c "$src/native/gamepad_test.c" -o /dev/null
          touch "$out"
        '' else ''
          ${pkgs.stdenv.cc}/bin/cc -x c -std=c11 -Wall -Wextra -Werror -pedantic-errors -I"$src/native" $(pkg-config --cflags x11) -c "$src/native/linux_input.c" -o /dev/null
          ${pkgs.stdenv.cc}/bin/cc -x c -std=c11 -Wall -Wextra -Werror -pedantic-errors -I"$src/native" -c "$src/native/gamepad_test.c" -o /dev/null
          touch "$out"
        '');
        package = self.packages.${system}.night-curtain;
      });

      devShells = eachSystem (system: pkgs: {
        default = pkgs.mkShell {
          packages = [
            btrc.packages.${system}.btrc-build
            btrc.packages.${system}.btrc-format
            btrc.packages.${system}.btrc-test
            btrc.packages.${system}.btrcpy
            pkgs.pkg-config
          ] ++ platformBuildInputs pkgs;
        };
      });
    };
}
