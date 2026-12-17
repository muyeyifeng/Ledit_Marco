"""Geometry checks for both modes of Draw Regular Boundary."""
from pathlib import Path
import subprocess
import tempfile
import shutil
import math

root = Path(__file__).resolve().parents[1]
outline = (root / "Ledit_Outline.h").read_text()
macro = (root / "Ledit_ContourMacros.c").read_text()
source = """
#define _USE_MATH_DEFINES
#include <math.h>
#include <limits.h>
#include <stdlib.h>
#include <stdio.h>
#include <assert.h>
#define WORLD_MAX INT_MAX
typedef struct { double x, y; } DPoint;
"""
source += outline[outline.index("typedef struct"):outline.index("int ReadLayoutOutline")]
source += outline[outline.index("void FreeLayoutOutline"):outline.index("int ReadLayoutDistance")]
source += macro[macro.index("    /* A rounded hexagon"):macro.index("    void CreateRegularContour(LLayer layer")]
source += r"""
int main(void)
{
    DPoint original[1024], centers[1024];
    BoundaryBridge helpers[1024];
    int n = 0;
    while (n < 1024 && scanf("%lf%lf", &original[n].x, &original[n].y) == 2)
        n++;
    for (int trial = 0; trial < 14; trial++)
    {
        int outer = trial < 2 || trial == 6 || trial == 7 || trial >= 12 ? 2300 : 2400;
        int reference = trial >= 10 ? 5800 : 5700;
        int circular = trial >= 6;
        int corner = circular ? reference : (trial >= 4 ? -1 : 4000);
        LayoutOutline out = {0};
        for (int i = 0; i < n; i++)
            centers[i] = original[trial % 2 ? (n + 1 - i) % n : i];
        int m = BuildRegularContour(centers, n, reference+3900, reference+outer, 3900+corner, outer+corner,
                                15800, 10, helpers, &out);
        assert(m == 10);
        for (int i = 0; i < m; i++)
        {
            BoundaryBridge bridge = helpers[i];
            for (int j = 0; j < 2; j++)
            {
                BoundaryContact joint = j ? bridge.to : bridge.from;
                DPoint delta = OutlineSubtract(bridge.center, centers[(i+j)%m]);
                double phi = atan2(joint.normal.y, joint.normal.x);
                double alpha = remainder(phi, M_PI/3);
                double support = cos(M_PI/6 - fabs(alpha)) * 2/sqrt(3.0);
                double core = reference - corner;
                double expected = 3900 + outer + 2*corner + 2*core*support;
                assert(fabs(OutlineDot(delta, joint.normal) - expected) < 1e-5);
                if (circular)
                {
                    DPoint base = centers[(i+j)%m];
                    assert(fabs(OutlineDistance(base, joint.point) - (reference+3900)) < 1e-5);
                    assert(fabs(OutlineDistance(bridge.center, joint.point) - (reference+outer)) < 1e-5);
                    assert(fabs(OutlineDistance(base, bridge.center) - expected) < 1e-5);
                }
            }
        }
        double shortest = 1e9, largest = 0;
        for (int i = 0; i < out.count; i++)
        {
            DPoint p = out.points[i], a = out.points[(i+out.count-1)%out.count], b = out.points[(i+1)%out.count];
            DPoint u = OutlineSubtract(p,a), v = OutlineSubtract(b,p);
            double angle = fabs(atan2(OutlineCross(u,v),OutlineDot(u,v))) * 180/M_PI;
            if (angle > 10) fprintf(stderr,"sharp %d %.0f %.0f %g\n",i,p.x,p.y,angle);
            largest = fmax(largest, angle);
            shortest = fmin(shortest, OutlineDistance(a,p));
            if (circular)
                assert(OutlineDistance(a,p) <= sqrt(2*(reference+3900)) + sqrt(2.0));
        }
        printf("trial=%d used=%d vertices=%d min=%g max_turn=%g area=%g\n",trial,m,out.count,shortest,largest,OutlineArea(&out));
        fflush(stdout);
        assert(shortest >= 10 && largest < 4);
        assert(OutlineArea(&out) > 2e9);
        FreeLayoutOutline(&out);
    }
}
"""
# One-pitch and two-pitch bridges, including a skipped site at the seam.
lattice = [(0,0),(1,1),(0,2),(1,3),(0,4),(2,4),(4,4),(5,3),(6,2),(5,1),(4,0),(2,0)]
data = "".join(f"{7900*x} {round(7900*math.sqrt(3)*y)}\n" for x,y in lattice)
with tempfile.TemporaryDirectory() as tmp:
    Path(tmp, "test.c").write_text(source)
    if shutil.which("cl"):
        cmd = ["cl", "/nologo", "/std:c11", "/O2", "test.c"]
    else:
        cmd = ["cc", "-std=gnu11", "-O2", "test.c", "-lm", "-o", "test.exe"]
    subprocess.run(cmd, cwd=tmp, check=True)
    subprocess.run([str(Path(tmp, "test.exe"))], cwd=tmp, input=data, text=True, check=True)
