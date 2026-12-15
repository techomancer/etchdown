# EtchDown

A SketchUp look alike 3D modeler for Vintage Unix Workstations. With focus on 3D printing. STL support. Use your vintage CAD workstation for modern 3D modeling!

| HP-UX 9 | AIX 4.3.3 | IRIX 6.5 |
|---|---|---|
| ![HP-UX 9](img/hpux.png) | ![AIX 4.3.3](img/aix.png) | ![IRIX 6.5](img/irix.png) |

## Platforms

| Platform | CPU | Graphics acceleration |
|---|---|---|
| HP-UX 9, 10.20, 11.x | PA-RISC | PEX 5.1 (HP-UX 9), OpenGL (HP-UX 11) |
| AIX 3.2, 4.x, 5.1 | POWER | none |
| IRIX 4.0.5, 5.3, 6.5 | MIPS | IRIS GL (IRIX 4, 5), OpenGL (IRIX 6.5) |
| OSF/1 3.2, Digital UNIX 4.0, Tru64 5.1 | Alpha | none |
| Linux | any | none |

Binaries are on the [Releases](https://github.com/tenox7/etchdown/releases) page.

## Build

```
make hpux9        # "make" alone lists the other platforms
./etchdown
```
