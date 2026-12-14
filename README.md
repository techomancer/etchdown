# EtchDown

A SketchUp-style 3D modeler for vintage Unix workstations, made for 3D printing.
Plain C89, X11 and Motif.

## Features

| Feature | What |
|---|---|
| Drawing | Line, Rectangle, Circle, Polygon, Arc, Offset, Follow Me |
| Editing | Push/Pull, Move, Rotate, Scale, Eraser, undo |
| Measuring | Tape Measure, Protractor, guides, typed sizes |
| Model | groups, components, tags, Solid Inspector |
| Views | wireframe, hidden line, shaded, X-ray |
| Files | STL in and out, OBJ, 3MF |
| Printing | printer beds, Drop to Bed |

## Platforms

| Platform | CPU |
|---|---|
| HP-UX 9, 10.20, 11.x | PA-RISC |
| AIX 3.2, 4.x, 5.1 | POWER |
| IRIX 4.0.5, 5.3, 6.5 | MIPS |
| OSF/1 3.2, Digital UNIX 4.0, Tru64 5.1 | Alpha |
| Linux | any |

Binaries are on the [Releases](https://github.com/tenox7/etchdown/releases) page.

## Build

```
make hpux9        # "make" alone lists the other platforms
./etchdown
```
