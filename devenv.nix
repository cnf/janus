{ pkgs, lib, config, inputs, espidf, ... }:

{
  name = "IDF devenv";
  # https://devenv.sh/basics/
  env.SOURCE_DATE_EPOCH = 0;
  env.FW_BUILD_TIME = 0;
  #env.IDF_VERSION = "v5.5.2";

#  overlays = [
#    (import "${inputs.esp-idf}/overlay.nix")
#  ];
  overlays = [ espidf.overlays.default ];

  # https://devenv.sh/packages/
  packages = [ 
    pkgs.git 
    #pkgs.espflash
    #pkgs.esptool
    #pkgs.python3
    pkgs.esp-idf
    #pkgs.clang
  ];

  # https://devenv.sh/languages/
  # languages.rust.enable = true;


  # https://devenv.sh/scripts/
  scripts.hello.exec = ''
  '';

  # https://devenv.sh/basics/
  enterShell = ''
    export SOURCE_DATE_EPOCH=$(date +%s)
    export FW_BUILD_TIME=$(date +%s)
    #esp-idf-shell
  '';

  # https://devenv.sh/tests/
  enterTest = ''
    echo "Running tests"
    git --version | grep --color=auto "${pkgs.git.version}"
  '';

  processes = {
    idf-mcp.exec = "idf.py mcp-server";
  };

  # https://devenv.sh/git-hooks/
  # git-hooks.hooks.shellcheck.enable = true;
#  git-hooks.hooks = {
#    golangci-lint.enable = true;
#    ripsecrets.enable = true;
#    trufflehog.enable = true;
#    gitleaks = {
#      enable = true;
#      entry = "${lib.getExe pkgs.gitleaks} git --pre-commit --redact --staged --verbose";
#      pass_filenames = false;
#    };
#  };


  # See full reference at https://devenv.sh/reference/options/
}
