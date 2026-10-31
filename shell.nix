{pkgs ? import <nixpkgs> {}}:
pkgs.mkShell {
  TCLLIBPATH = "${pkgs.tclPackages.tcllib}/lib";
  nativeBuildInputs = with pkgs.buildPackages; [
    bison
    cairo
    flex
    libbsd
    libevent
    libxkbcommon
    libxml2
    ncurses
    pango
    pkg-config
    pixman
    wayland
    wayland-scanner
    wayland-protocols
    xwayland
    meson
    lowdown
    python3
    tcl
    tk
    tclPackages.tcllib
  ];
}
