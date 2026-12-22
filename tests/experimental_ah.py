"""Compile the actual quarter profile, regular boundary and array code without UPI.
Optional argument: a GDS containing 0_DRIE (requires gdstk and shapely).
"""
from pathlib import Path
import os
import subprocess
import tempfile
import sys

root = Path(__file__).resolve().parents[1]
outline = (root / 'Ledit_Outline.h').read_text()
macro = (root / 'Ledit_ContourMacros.c').read_text()
ah = (root / 'Ledit_ExperimentalAH.h').read_text()
src = r"""
#define _USE_MATH_DEFINES
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include <limits.h>
#undef NDEBUG
#include <assert.h>
#define WORLD_MAX INT_MAX
typedef struct { double x,y; } DPoint;
typedef struct { long x,y; } LPoint;
typedef int LCell,LLayer;
typedef void *LObject;
LPoint LPoint_Set(long x,long y) { LPoint p={x,y}; return p; }
"""
src += outline[outline.index('typedef struct'):outline.index('int ReadLayoutOutline')]
src += outline[outline.index('void FreeLayoutOutline'):outline.index('int ReadLayoutDistance')]
src += macro[macro.index('    /* A rounded hexagon'):macro.index('    void CreateRegularContour(LLayer layer')]
src += ah[ah.index('typedef struct'):ah.index('/* Keep operands')]
src += r"""
static int guides, outside, counts[AHCount];
static LPoint sites[5000];
static int parts[5000];
static LayoutOutline hex;
static LayoutOutline boundary;
LObject WriteRoundedOutline(int c,int l,LayoutOutline *s) {
    assert(s->count>10);
    if (!boundary.count)
        for(int i=0;i<s->count;i++) assert(OutlineAppend(&boundary,s->points[i]));
    else if (!hex.count)
        for(int i=0;i<s->count;i++) assert(OutlineAppend(&hex,s->points[i]));
    return &boundary;
}
"""
src += ah[ah.index('/* Positive inside'):ah.index('int AHClone')]
src += r"""
#define AHNear(a,b) 0
#define LCircle_New(c,l,p,r) (sites[guides]=p,parts[guides]=k,++guides)
typedef int RoundedPolygonResult;
enum {RoundCreated,RoundWriteFailed,RoundSameGeometry,RoundUnfit,LBoolOp_AND,LBoolOp_SUBTRACT};
static int splits;
static double fragmentArea=100, attempts[3];
static int attemptCount,success;
#define LObject_Area(o) fragmentArea
#define LObject_Copy(c,l,o) (++counts[c],(o))
int TryFit(double radius) {
    assert(attemptCount<3);
    attempts[attemptCount++]=radius;
    return attemptCount==success ? RoundSameGeometry : RoundUnfit;
}
#define CreateRoundedPolygon(w,l,o,r,s,p,a) TryFit(r)
#define AHClone(a,b) 1
int AHOperation(AHBuild *b,AHSet *a,int op,int amount,AHSet *mask) {
    assert(op==LBoolOp_AND);
    if(mask==&b->quarter) splits++;
    else {
        assert(mask==&b->clip);
        if (success) fragmentArea=40;
    }
    return 1;
}
"""
src += ah[ah.index('int AHFinish'):ah.index('int AHRun')].replace(
    'if (d < -b->radius) continue;',
    'if (d < -b->radius) continue; if (d<0) outside++;')
src += r"""
int main(void) {
    AHBuild b={0};
    for(int k=0;k<AHCount;k++) b.cells[k]=k;
    double x,y;
    while(scanf("%lf%lf",&x,&y)==2) assert(OutlineAppend(&b.die,OutlinePoint(x,y)));
    b.limit=b.die;
    b.pitch=15800; b.radius=5700; b.corner=4000; b.minimum=2000; b.step=10;
    for(success=1;success<=4;success++) {
        AHSet cut={0},plain={0};
        attemptCount=0;
        fragmentArea=100;
        assert(AHAdd(&cut,&boundary));
        assert(AHFinish(&b,AHTop,&cut,&plain,&b.flap[2]));
        assert(attemptCount==(success<4 ? success : 3));
        for(int t=0;t<attemptCount;t++) assert(attempts[t]==4000-1000*t);
        assert(plain.n==(success<4) && counts[AHReview]==(success==4));
        free(cut.v);
        free(plain.v);
    }
    assert(b.review==1 && b.minimumFits==1 && b.middleFits==1 && counts[AHTop]==3);
    success=0;
    for(int scale=70;scale<=80;scale+=10) {
        AHSet set={0};
        b.scale=scale/100.;
        assert(AHProfile(&b,78,46));
        assert(b.diagonal>b.width && b.diagonal<b.rows+b.width);
        assert(AHBoundary(&b,&set,3900,2300));
        fprintf(stderr,"rows %d width %d diag %d area %.0f\n",b.rows,b.width,b.diagonal,OutlineArea(&boundary));
        assert(OutlineArea(&boundary)>4e11);
        b.exclusion=boundary;
        int n=0;
        for(int j=0;j<=b.rows;j++) for(int i=j%2;i<=AHEnd(&b,j);i+=2) {
            LPoint p=AHSite(&b,i,j);
            assert(AHClearance(&b.die,p.x/b.scale,p.y/b.scale)*b.scale>=b.radius);
            assert(AHClearance(&boundary,p.x,p.y)>b.radius);
            n++;
        }
        guides=outside=splits=0;
        for(int k=0;k<4;k++) counts[k]=0;
        assert(AHArrays(&b,78,46));
        assert(splits==0);
        AHSet ready={0};
        assert(AHFinish(&b,AHP2,&set,&ready,&b.flap[0]) && splits==1);
        free(ready.v);
        for(int a=0;a<b.helperCount;a++) {
            int s=0;
            for(int t=0;t<guides;t++)
                s+=sites[t].x==b.helpers[a].center.x && sites[t].y==b.helpers[a].center.y
                    && parts[t]==b.helpers[a].part;
            assert(s==1);
        }
        double seam=HUGE_VAL;
        for(int a=0;a<guides;a++) if(parts[a])
            for(int t=0;t<a;t++) if(parts[t] && parts[t]!=parts[a])
                seam=fmin(seam,hypot(sites[t].x-sites[a].x,sites[t].y-sites[a].y));
        fprintf(stderr,"anchors %d seam %.2f offsets %.1f (%.1f,%.1f) %.1f\n",
                b.helperCount,seam,b.offset[AHTop].y,b.offset[AHSlope].x,b.offset[AHSlope].y,b.offset[AHSide].x);
        assert(seam>b.pitch);
        free(b.helpers);
        b.helperCount=0;
        assert(counts[0]==n && guides==n+counts[1]+counts[2]+counts[3] && outside>0);
        fprintf(stderr,"%d%%: inner %d top %d diagonal %d side %d outside centers %d\n",
                scale,n,counts[1],counts[2],counts[3],outside);
        printf("%d\n",boundary.count);
        for(int i=0;i<boundary.count;i++) printf("%.0f %.0f\n",boundary.points[i].x,boundary.points[i].y);
        printf("%d\n",hex.count);
        for(int i=0;i<hex.count;i++) printf("%.0f %.0f\n",hex.points[i].x,hex.points[i].y);
        printf("%d\n",guides-n);
        for(int a=0;a<guides;a++) if(parts[a]) printf("%ld %ld %d\n",sites[a].x,sites[a].y,parts[a]);
        free(set.v);
        FreeLayoutOutline(&boundary);
        boundary=(LayoutOutline){0};
    }
}
"""
points = [(-595,-595),(595,-595),(595,595),(-595,595)]
if len(sys.argv)>1:
    import gdstk
    from shapely import Polygon, union_all
    cells = {c.name:c for c in gdstk.read_gds(sys.argv[1]).cells}
    cell = cells['0_DRIE']
    die = union_all([Polygon(p.points) for p in cell.polygons if p.layer==118])
    x0,y0,x1,y1 = die.bounds
    points = [(x-(x0+x1)/2,y-(y0+y1)/2) for x,y in die.exterior.coords]
data = ''.join(f'{x*1000} {y*1000}\n' for x,y in points)
with tempfile.TemporaryDirectory() as temp:
    Path(temp,'check.c').write_text(src)
    cc = [os.environ.get('CC','cc')]
    if Path(cc[0]).stem=='zig':
        cc.append('cc')
    subprocess.run(cc+['-std=gnu11','-O2',str(Path(temp,'check.c')),'-lm','-o',str(Path(temp,'check.exe'))],check=True)
    result = subprocess.run([str(Path(temp,'check.exe'))],text=True,input=data,check=True,stdout=subprocess.PIPE)
    if len(sys.argv)>1:
        rows=iter(result.stdout.splitlines())
        for scale in (70,80):
            p=Polygon([tuple(map(float,next(rows).split())) for _ in range(int(next(rows)))])
            assert p.is_valid and p.contains(Polygon([(-1,-1),(1,-1),(1,1),(-1,1)]))
            from shapely.affinity import scale as resize, translate
            hexagon=Polygon([tuple(map(float,next(rows).split())) for _ in range(int(next(rows)))])
            sites=[tuple(map(int,next(rows).split())) for _ in range(int(next(rows)))]
            from shapely import Point
            gaps=[(p.distance(translate(hexagon,x,y)),x,y,k) for x,y,k in sites if p.distance(Point(x,y))<10000]
            print('minimum P2 gap (nm)',min(gaps))
            assert {k for _,_,_,k in gaps}=={1,2,3}
            assert min(gaps)[0]>=2297  # DBU and arc sampling tolerance
            p2=translate(resize(p,xfact=.001,yfact=.001,origin=(0,0)),(x0+x1)/2,(y0+y1)/2)
            assert die.buffer(-5).contains(p2.buffer(2.3))
            flap=cells.get(f'1_AH_Flap_0_{scale//10}_15_8_NEW')
            if flap:
                mask=union_all([Polygon(o.points) for o in flap.polygons if o.layer==50])
                grown=mask.buffer(2.3)
                remaining=p2.difference(grown)
                assert remaining.is_valid and remaining.area>0
                assert remaining.intersection(grown).area<1e-6
                print(f'{scale}% P2 reference cut area {abs(p2.area-remaining.area):.3f} um^2')
            # Force a crossing even if the supplied Flap happens to miss P2.
            tip=max(p2.exterior.coords,key=lambda q:q[0]+q[1])
            disk=Point(tip).buffer(16,quad_segs=128)
            exclusion=disk.buffer(2.3)
            cut=p2.difference(exclusion)
            assert cut.is_valid and 0<cut.area<p2.area
            assert abs(cut.distance(disk)-2.3)<.001
            assert abs(p2.difference(exclusion.buffer(3.9)).distance(disk)-6.2)<.001
