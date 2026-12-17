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
source += fillet[fillet.index("double FilletEdgeLength("):fillet.index("typedef enum\n{\n    RoundCreated")]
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

/* Check that a successful output actually retained and rounded the lobe.
   Measure in the local coordinates of the input, independently of RollingFit. */
int failures = 0;
void checkPeak(DPoint *points, int n, double r, double peak)
{
    double step = 10 + sqrt(2.0);
    for (int trial = 0; trial < 48; trial++)
    {
        LayoutOutline input = {0}, output = {0};
        double angle = (trial % 24) * M_PI / 48, c = cos(angle), s = sin(angle);
        for (int i = 0; i < n; i++)
        {
            int index = (trial + (trial % 2 ? n-i : i)) % n;
            DPoint p = points[index];
            double x = c*p.x - s*p.y, y = s*p.x + c*p.y;
            if (trial >= 24)
            {
                x = round(x);
                y = round(y);
            }
            assert(OutlineAppend(&input, OutlinePoint(x,y)));
        }
        DPoint original[12];
        memcpy(original, input.points, n * sizeof(DPoint));
        double applied = 0;
        if (!RoundFilletContour(&input, &output, r, 10, step, &applied))
        {
            fprintf(stderr, "failed peak=%g radius=%g trial=%d\\n", peak, r, trial);
            failures++;
            FreeLayoutOutline(&input);
            FreeLayoutOutline(&output);
            continue;
        }
        assert(input.count == n && memcmp(original, input.points, n * sizeof(DPoint)) == 0);
        assert(ValidateRoundedOutline(&output, 10, 0));
        assert(RollingFit(&output, r, step));
        double extreme = 0;
        for (int i = 0; i < output.count; i++)
        {
            DPoint q = output.points[i];
            double x = c*q.x + s*q.y, y = -s*q.x + c*q.y;
            if (fabs(x - 2000) < 600 && y < 600)
                extreme = peak < 0 ? fmin(extreme, y) : fmax(extreme, y);
        }
        assert(extreme/peak > 0.05 && extreme/peak < 0.995);
        FreeLayoutOutline(&input);
        FreeLayoutOutline(&output);
    }
}

int main(void)
{
    LayoutOutline legacy = {0};
    DPoint recovered;
    assert(OutlineAppend(&legacy, OutlinePoint(-500,-100)));
    assert(OutlineAppendArc(&legacy, OutlinePoint(0,0), 100, -M_PI/2, M_PI/2, 20, 0, 1));
    int right = legacy.count - 1;
    assert(OutlineAppend(&legacy, OutlinePoint(100,500)));
    assert(InferFilletCorner(&legacy, 0, right, right-1, 24, &recovered));
    legacy.points[4].y -= 15;
    assert(!InferFilletCorner(&legacy, 0, right, right-1, 24, &recovered));
    FreeLayoutOutline(&legacy);

    LayoutOutline chain = {0};
    DPoint nearGrid[] = {{0.6,0.6},{10.4,0.6},{10.4,10.4},{0.6,10.4}};
    for (int i = 0; i < 4; i++)
        assert(OutlineAppend(&chain, nearGrid[i]));
    assert(SnapShortFilletChords(&chain, 10));
    for (int i = 0; i < 4; i++)
        assert(FilletEdgeLength(&chain, i) >= 10);
    FreeLayoutOutline(&chain);
    DPoint tooth[] = {{0,0},{1900,0},{2000,-150},{2100,0},{4000,0},{4000,2000},{0,2000}};
    DPoint low[] = {{0,0},{1900,0},{2000,-50},{2100,0},{4000,0},{4000,2000},{0,2000}};
    DPoint notch[] = {{0,0},{1800,0},{2000,300},{2200,0},{4000,0},{4000,2000},{0,2000}};
    DPoint tiny[] = {{0,0},{1980,0},{2000,80},{2020,0},{4000,0},{4000,2000},{0,2000}};
    DPoint cap[] = {{0,0},{1950,0},{1950,-300},{2000,-450},{2050,-300},{2050,0},
                    {4000,0},{4000,2000},{0,2000}};
    checkPeak(tooth,7,500,-150);
    checkPeak(low,7,500,-50);
    checkPeak(notch,7,500,300);
    checkPeak(tiny,7,16,80);
    checkPeak(cap,9,300,-450);
    DPoint pair[] = {{0,0},{1900,0},{2000,-150},{2100,0},{4800,0},{5000,300},
                     {5200,0},{7000,0},{7000,2000},{0,2000}};
    check(pair,10,500,1);
    DPoint jitter[] = {{800,1},{1200,0},{1900,0},{2000,-50},{2100,0},{4000,0},
                       {4000,2000},{0,2000},{0,0},{500,-1}};
    LayoutOutline noisy = {0}, clean = {0};
    for (int i = 0; i < 10; i++)
        assert(OutlineAppend(&noisy, jitter[i]));
    assert(PrepareFilletContour(&noisy, &clean));
    assert(noisy.count == 10 && clean.count == 7);
    FreeLayoutOutline(&noisy);
    FreeLayoutOutline(&clean);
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
    assert(!failures);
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
