"""Run with Python and a C compiler in PATH (MSVC developer shell on Windows)."""
from pathlib import Path
import shutil
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
outline = (root / "Ledit_Outline.h").read_text()
fillet = (root / "Ledit_Fillet.h").read_text()
# Exclude only the L-Edit object I/O and dialogs.
source = """
#define _USE_MATH_DEFINES
#include <math.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#define WORLD_MAX INT_MAX
typedef struct { double x, y; } DPoint;
"""
source += outline[outline.index("typedef struct"):outline.index("int ReadLayoutOutline")]
source += outline[outline.index("void FreeLayoutOutline"):outline.index("int ReadLayoutDistance")]
source += fillet[fillet.index("#define ROUNDED_MAX_TURN"):fillet.index("LObject WriteRoundedOutline")]
source += fillet[fillet.index("void PreserveTessellatedFillets"):fillet.index("#define FILLET_SOURCE_PROPERTY")]
source += """
void check(DPoint *points, int n, double r, int expected)
{
    double step = 10 + sqrt(2.0);
    for (int reverse = 0; reverse < 2; reverse++)
    {
        LayoutOutline input = {0}, output = {0};
        double applied = 0;
        for (int i = 0; i < n; i++)
            assert(OutlineAppend(&input, points[reverse ? n-1-i : i]));
        assert(!RollingFit(&input, r, step));
        int valid = RoundFilletContour(&input, &output, r, 10, step, &applied);
        printf("n=%d r=%g reverse=%d valid=%d vertices=%d\\n", n,r,reverse,valid,output.count);
        fflush(stdout);
        assert(valid == expected);
        if (valid)
        {
            assert(ValidateRoundedOutline(&output, 10, 0));
            assert(RollingFit(&output, r, step));
        }
        FreeLayoutOutline(&input);
        FreeLayoutOutline(&output);
    }
}

int main(void)
{
    DPoint box[] = {{0,0},{4000,0},{4000,2000},{0,2000}};
    DPoint bevel[] = {{0,0},{3985,0},{4000,15},{4000,2000},{0,2000}};
    DPoint shallow[] = {{0,0},{2000,-300},{4000,0},{4000,2000},{0,2000}};
    DPoint cluster[] = {{0,0},{1600,0},{1618,3},{1634,11},{1645,24},{1648,40},{1648,2000},{0,2000}};
    DPoint elbow[] = {{0,0},{4000,0},{4000,1500},{1500,1500},{1500,4000},{0,4000}};
    check(box,4,500,1);
    check(box,4,1000,0);
    check(box,4,1100,0);
    check(bevel,5,500,1);
    check(shallow,5,500,1);
    check(cluster,8,500,1);
    check(elbow,6,500,1);
    double step = 10 + sqrt(2.0), applied = 0;
    LayoutOutline input = {0}, partial = {0}, repaired = {0};
    LayoutFillet corners[5];
    for (int i = 0; i < 5; i++)
        assert(OutlineAppend(&input, shallow[i]));
    input.smooth[1] = 1;
    assert(BuildRoundedOutline(&input, &partial, corners, 500, step, 1));
    assert(ValidateRoundedOutline(&partial, 10, 0));
    assert(!RollingFit(&partial, 500, step));
    assert(RoundFilletContour(&partial, &repaired, 500, 10, step, &applied));
    assert(RollingFit(&repaired, 500, step));
    for (int i = 0; i < repaired.count; i++)
        assert(repaired.points[i].y > -300);
    FreeLayoutOutline(&input);
    FreeLayoutOutline(&partial);
    FreeLayoutOutline(&repaired);

    LayoutOutline channel = {0};
    for (int i = 0; i < 4; i++)
        assert(OutlineAppend(&channel, box[i]));
    assert(!RollingSingleContact(&channel, 0, OutlinePoint(2000,1000), 1000, 998));
    FreeLayoutOutline(&channel);

    DPoint ledge[] = {{0,0},{10000,0},{10000,3000},{2000,3000},{2000,2000},
                      {1500,2000},{1500,3000},{0,3000}};
    LayoutOutline passage = {0};
    for (int i = 0; i < 8; i++)
        assert(OutlineAppend(&passage, ledge[i]));
    assert(!RollingSpan(&passage, 0, OutlinePoint(1000,0), OutlinePoint(9000,0),
                        OutlinePoint(1000,1000), OutlinePoint(9000,1000), M_PI/2, 1000, 998, 0));
    FreeLayoutOutline(&passage);
    LayoutOutline disk = {0};
    assert(OutlineAppendArc(&disk, OutlinePoint(0,0), 500, 0, 2*M_PI, step, 0, 1));
    assert(ValidateRoundedOutline(&disk, 10, 1));
    assert(RollingFit(&disk, 500, step));
    FreeLayoutOutline(&disk);
    LayoutOutline crescent = {0};
    FilletBoundaryCircle outer = {{0,0},3000,1}, inner = {{1500,0},2700,-1};
    assert(BuildCrescentFillets(&crescent, outer, inner, 500, step));
    CloseLayoutOutline(&crescent);
    assert(ValidateRoundedOutline(&crescent, 10, 0));
    assert(RollingFit(&crescent, 500, step));
    FreeLayoutOutline(&crescent);
    puts("rolling fillet checks passed");
    return 0;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    Path(tmp, "test.c").write_text(source)
    if shutil.which("cl"):
        cmd = ["cl", "/nologo", "/std:c11", "/O2", "/I", str(root), "test.c"]
    else:
        cmd = ["cc", "-std=gnu11", "-O2", "-I", str(root), "test.c", "-lm", "-o", "test.exe"]
    macro = (root / "Ledit_ShapeConversionMacros.c").read_text()
    body = macro[macro.index("#include"):macro.index("} /* End of ShapeConversionMacros.")]
    Path(tmp, "macro.c").write_text("#define _USE_MATH_DEFINES\n" + body)
    syntax = (["cl", "/nologo", "/std:c11", "/Zs", "/I", str(root), "macro.c"]
              if shutil.which("cl") else ["cc", "-std=gnu11", "-fsyntax-only", "-I", str(root), "macro.c"])
    subprocess.run(syntax, cwd=tmp, check=True)
    subprocess.run(cmd, cwd=tmp, check=True)
    subprocess.run([str(Path(tmp, "test.exe"))], cwd=tmp, check=True)
