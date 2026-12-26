"""Compile the actual quarter profile, regular boundary and array code without UPI.
Optional argument: a GDS containing 0_DRIE (requires gdstk and shapely).
Use --cut FILE to replay a single two-corner LeditPolygon cut report.
"""
from pathlib import Path
import os
import subprocess
import tempfile
import sys

root = Path(__file__).resolve().parents[1]
outline = (root / 'Ledit_Outline.h').read_text()
macro = (root / 'Ledit_Macros.c').read_text()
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
src += macro[macro.index('\t/* A rounded hexagon'):macro.index('\tvoid CreateRegularContour(LLayer layer')]
fillet = (root / 'Ledit_Fillet.h').read_text()
src += '#include <string.h>\n'
src += fillet[fillet.index('#define ROUNDED_MAX_TURN'):fillet.index('LObject WriteRoundedOutline')]
src += fillet[fillet.index('void PreserveTessellatedFillets'):fillet.index('#define FILLET_SOURCE_PROPERTY')]
src += r"""
#include "Ledit_AHCutFillet.h"

/* Four original 8 um corners and a U-shaped cut from the top. The left
   shoulder has room for 8 um. Only the right shoulder is constrained. */
void CheckLocal(double room, int reverse, int shift, int asFlap)
{
    LayoutOutline original={0},mask={0},input={0},out={0};
    double radii[AHTierCount];
    AHFilletRadii(8000,1850,radii);
    int tier=room>=8000 ? 0 : room>=6462.5 ? 1 : room>=4925 ? 2 : room>=3387.5 ? 3 : 4;
    double right=22000-room,left=-10000;
    DPoint centers[]={{22000,12000},{-22000,12000},{-22000,-12000},{22000,-12000}};
    assert(OutlineAppend(&mask,OutlinePoint(right,30000)));
    assert(OutlineAppendArc(&mask,OutlinePoint((right+left)/2,5000),
                           (right-left)/2,0,-M_PI,0,0.5,1));
    assert(OutlineAppend(&mask,OutlinePoint(left,30000)));
    for(int j=0;j<4;j++) {
        assert(OutlineAppendArc(&original,centers[j],8000,j*M_PI/2,M_PI/2,0,0.5,1));
        if(j==0) {
            assert(OutlineAppend(&original,OutlinePoint(right,20000)));
            for(int k=1;k<mask.count-1;k++) assert(OutlineAppend(&original,mask.points[k]));
            assert(OutlineAppend(&original,OutlinePoint(left,20000)));
        }
    }
    for(int j=0;j<original.count;j++) {
        int k=(shift+(reverse ? original.count-j : j))%original.count;
        DPoint p=original.points[k];
        assert(OutlineAppend(&input,OutlinePoint(round(p.x),round(p.y))));
    }
    int fits[AHTierCount]={0};
    int fit=AHLocalFillets(&input,asFlap ? NULL : &mask,asFlap ? &mask : NULL,
                           asFlap,radii,10,&out,fits);
    if(room<1850) assert(!fit);
    else {
        assert(fit==1 && fits[0]==1+(tier==0) && fits[tier]>0);
        int retained=0;
        for(int i=0;i<input.count;i++) {
            DPoint p=input.points[i];
            if(fabs(p.x)<22000) continue;
            int found=0;
            for(int j=0;j<out.count;j++) if(!OutlineDistance(p,out.points[j])) found++;
            assert(found==1);
            retained++;
        }
        assert(retained>200);
        double r=radii[tier];
        int rightArc=0,leftArc=0;
        for(int i=0;i<out.count;i++) {
            DPoint p=out.points[i];
            if(fabs(hypot(p.x-right-r,p.y-20000+r)-r)<1) rightArc++;
            if(fabs(hypot(p.x-left+8000,p.y-12000)-8000)<1) leftArc++;
        }
        assert(rightArc>20 && leftArc>80);
        /* A snapped mask can misplace the first change of edge owner.
           The geometric corner must still be rounded at the same radius. */
        mask.points[0].x+=4;
        memset(fits,0,sizeof(fits));
        assert(AHLocalFillets(&input,NULL,&mask,1,radii,10,&out,fits)==1);
        assert(fits[0]==1+(tier==0) && fits[tier]>0);
    }
    FreeLayoutOutline(&input); FreeLayoutOutline(&original);
    FreeLayoutOutline(&mask); FreeLayoutOutline(&out);
}

void CheckCuts(void)
{
    for(int rev=0;rev<=1;rev++) for(int f=0;f<=1;f++)
        for(int i=0;i<7;i++) CheckLocal((double[]){1000,1900,3000,4000,6000,7000,9000}[i],rev,f ? 73 : 0,f);
    /* The largest fitting pair on this 7.5 um face sums to 6.775 um. */
    LayoutOutline s={0},mask={0},out={0};
    double r[AHTierCount];
    AHFilletRadii(8000,8000,r);
    for(int i=0;i<AHTierCount;i++) assert(r[i]==8000);
    AHFilletRadii(8000,1850,r);
    assert(r[0]==8000 && r[1]==6462.5 && r[2]==4925 && r[3]==3387.5 && r[4]==1850);
    int fits[AHTierCount]={0};
    assert(OutlineAppend(&s,OutlinePoint(0,0)) && OutlineAppend(&s,OutlinePoint(7500,0)));
    assert(OutlineAppendArc(&s,OutlinePoint(3750,20000),3750,0,M_PI,0,0.5,1));
    assert(OutlineAppend(&mask,OutlinePoint(-500,0)));
    assert(OutlineAppend(&mask,OutlinePoint(8000,0)));
    assert(OutlineAppend(&mask,OutlinePoint(8000,30000)));
    assert(AHLocalFillets(&s,&mask,NULL,0,r,10,&out,fits)==1);
    assert((fits[3]==2 || (fits[2]==1 && fits[4]==1)) && RoundedOutlineIsSimple(&out));
    memset(fits,0,sizeof(fits));
    assert(AHRecoverFillets(&s,r,10,&out,fits)==1);
    assert(fits[3]==2);
    DPoint tips[]={{0,0},{7500,0}};
    int top=0;
    for(int i=1;i<out.count;i++) if(out.points[i].y>out.points[top].y) top=i;
    out.points[top].y+=500;
    assert(!AHUnchangedAwayFromCuts(&out,&s,tips,2,3700));
    FreeLayoutOutline(&s); FreeLayoutOutline(&mask); FreeLayoutOutline(&out);
}
"""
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
enum {LBoolOp_AND,LBoolOp_SUBTRACT};
static int splits;
static double fragmentArea=100;
static int success;
#define LObject_Area(o) fragmentArea
#define LObject_Copy(c,l,o) (++counts[c],(o))
#define AHFilletFragment(b,k,f,o) (success==1)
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
"""
src += (root/'Ledit_ExtendHex.h').read_text().split('void ExtendRoundedHexagon')[0]+'\n#endif\n'
src += r"""
void CheckThin(int reverse,int height) {
    LayoutOutline s={0},out={0};
    double radii[5];
    int fits[5]={0};
    AHFilletRadii(4000,1850,radii);
    double r=6000,half=acos(1-height/r);
    for(int j=0;j<=80;j++) {
        double angle=M_PI/2+reverse*(2*j/80.-1)*half;
        DPoint p=OutlineArcPoint(OutlinePoint(0,height-r),r,angle);
        assert(OutlineAppend(&s,OutlinePoint(round(p.x),round(p.y))));
    }
    int ok=AHThinFillets(&s,radii,10,&out,fits);
    assert(ok==(height>3700));
    if(ok) assert(fits[4]==2 && RollingFit(&out,1850,10+sqrt(2.)));
    FreeLayoutOutline(&s); FreeLayoutOutline(&out);
}

void CheckExtend(void) {
    for(int dir=-1;dir<=1;dir+=2) for(int k=0;k<6;k++) {
        LayoutOutline s={0},out={0};
        for(int i=0;i<6;i++) {
            DPoint c=OutlineArcPoint(OutlinePoint(0,0),3400/sqrt(3.0),dir*(i+.5)*M_PI/3);
            for(int j=0;j<=34;j++) {
                DPoint v=OutlineArcPoint(c,4000,dir*(i+j/34.)*M_PI/3);
                assert(OutlineAppend(&s,OutlinePoint(round(v.x),round(v.y))));
            }
        }
        DPoint pick=OutlineArcPoint(OutlinePoint(0,0),5700,k*M_PI/3);
        assert(ExtendHexSide(&s,pick,1850,10,&out));
        assert(AHClearance(&out,pick.x,pick.y)>2800);
        assert(OutlineArea(&out)>OutlineArea(&s));
        /* All twelve placements share one click at (0,0). Even an
           off-axis click must give exactly the same translated outline. */
        DPoint offset=OutlineArcPoint(OutlinePoint(0,0),-30000,k*M_PI/3+dir*0.42);
        offset.x=round(offset.x);offset.y=round(offset.y);
        for(int j=0;j<s.count;j++) {
            s.points[j].x+=offset.x;s.points[j].y+=offset.y;
        }
        LayoutOutline batch={0};
        assert(ExtendHexSide(&s,OutlinePoint(0,0),1850,10,&batch));
        assert(batch.count==out.count);
        for(int j=0;j<out.count;j++) {
            assert(batch.points[j].x==out.points[j].x+offset.x);
            assert(batch.points[j].y==out.points[j].y+offset.y);
        }
        FreeLayoutOutline(&batch);
        FreeLayoutOutline(&out); FreeLayoutOutline(&s);
    }
}

int main(int argc,char **argv) {
    CheckExtend(); CheckThin(1,3800); CheckThin(-1,3800); CheckThin(1,3600);
    CheckCuts();
    if(argc>1) {
        LayoutOutline s={0},out={0},mask={0};
        double x,y,r[AHTierCount];
        AHFilletRadii(8000,1850,r);
        int first=-1,last=-1,fits[AHTierCount]={0};
        while(scanf("%lf%lf",&x,&y)==2) assert(OutlineAppend(&s,OutlinePoint(x,y)));
        for(int i=0;i<s.count;i++) if(fabs(FilletTurnAt(&s,i))>M_PI/18) {
            if(first<0) first=i;
            else { assert(last<0); last=i; }
        }
        assert(first>=0 && last>first);
        for(int i=first;i<=last;i++) assert(OutlineAppend(&mask,s.points[i]));
        int status=AHLocalFillets(&s,NULL,&mask,1,r,10,&out,fits);
        if(!status) status=AHRecoverFillets(&s,r,10,&out,fits);
        assert(status==1 && ValidateRoundedOutline(&out,10,0));
        assert(RollingFit(&out,1850,10+sqrt(2.0)));
        fprintf(stderr,"cut: %d -> %d vertices, tiers %d/%d/%d/%d/%d\n",s.count,out.count,fits[0],fits[1],fits[2],fits[3],fits[4]);
        FreeLayoutOutline(&s); FreeLayoutOutline(&out); FreeLayoutOutline(&mask);
        return 0;
    }
    AHBuild b={0};
    for(int k=0;k<AHCount;k++) b.cells[k]=k;
    double x,y;
    while(scanf("%lf%lf",&x,&y)==2) assert(OutlineAppend(&b.die,OutlinePoint(x,y)));
    b.limit=b.die;
    b.pitch=36500; b.radius=(b.pitch-4600)/2; b.corner=8000; b.minimum=1850; b.step=10;
    for(success=1;success<=2;success++) {
        AHSet cut={0},plain={0};
        fragmentArea=100;
        assert(AHAdd(&cut,&boundary));
        assert(AHFinish(&b,AHTop,&cut,&plain,&b.flap[2]));
        assert(plain.n==(success==1) && counts[AHReview]==(success==2));
        free(cut.v);
        free(plain.v);
    }
    assert(b.review==1 && counts[AHTop]==1);
    success=0;
    for(int scale=70;scale<=80;scale+=10) {
        AHSet set={0};
        b.scale=scale/100.;
        assert(AHProfile(&b,35,21,3900,2300));
        assert(b.diagonal>b.width && b.diagonal<b.rows+b.width);
        assert(AHBoundary(&b,&set,3900,2300));
        fprintf(stderr,"rows %d width %d diag %d area %.0f\n",b.rows,b.width,b.diagonal,OutlineArea(&boundary));
        assert(OutlineArea(&boundary)>4e11);
        b.exclusion=boundary;
        int n=0;
        for(int j=0;j<=b.rows;j++) for(int i=j%2;i<=AHEnd(&b,j);i+=2) {
            LPoint p=AHSite(&b,i,j);
            assert(AHClearance(&b.limit,p.x,p.y)>=b.radius+6200);
            assert(AHClearance(&boundary,p.x,p.y)>b.radius);
            n++;
        }
        guides=outside=splits=0;
        for(int k=0;k<4;k++) counts[k]=0;
        assert(AHArrays(&b,35,21));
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
if '--cut' in sys.argv:
    index=sys.argv.index('--cut')
    rows=[line.split() for line in Path(sys.argv[index+1]).read_text(encoding='utf-8-sig').splitlines() if line.strip()]
    fields={r[0]:r[1] for r in rows if len(r)==2}
    assert fields['polygon_count']=='1' and float(fields['um_per_dbu'])==0.001
    cut=''.join(f'{r[2]} {r[3]}\n' for r in rows if r[0]=='raw')
    del sys.argv[index:index+2]
else:
    cut=None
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
    subprocess.run(cc+['-std=gnu11','-O2','-I',str(root),str(Path(temp,'check.c')),'-lm','-o',str(Path(temp,'check.exe'))],check=True)
    if cut:
        for data_cut in (cut,'\n'.join(reversed(cut.splitlines()))):
            subprocess.run([str(Path(temp,'check.exe')),'cut'],text=True,input=data_cut,check=True)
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
            gaps=[(p.distance(translate(hexagon,x,y)),x,y,k) for x,y,k in sites if p.distance(Point(x,y))<20000]
            print('minimum P2 gap (nm)',min(gaps))
            assert {k for _,_,_,k in gaps}=={1,2,3}
            assert min(gaps)[0]>=2297  # DBU and arc sampling tolerance
            p2=translate(resize(p,xfact=.001,yfact=.001,origin=(0,0)),(x0+x1)/2,(y0+y1)/2)
            goal=resize(die,xfact=scale/100,yfact=scale/100,origin=((x0+x1)/2,(y0+y1)/2))
            assert goal.difference(p2).area>0 and p2.difference(goal).area>0
            assert abs((p2.area/die.area)**0.5-scale/100)<0.015
            assert die.buffer(-2.8).contains(p2.buffer(2.3))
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
