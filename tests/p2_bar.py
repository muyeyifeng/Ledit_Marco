"""Exercise P2 BAR geometry. Check boolean operands with a mock UPI."""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]

def section(name, start, stop):
    text = (root / name).read_text()
    i = text.index(start)
    return text[i:text.index(stop, i)]

src = r"""
#define _USE_MATH_DEFINES
#include <math.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#undef NDEBUG
#include <assert.h>
#define WORLD_MAX INT_MAX
typedef struct { double x, y; } DPoint;
"""
src += section('Ledit_Outline.h','typedef struct','int ReadLayoutOutline')
src += section('Ledit_Outline.h','void FreeLayoutOutline','int ReadLayoutDistance')
src += section('Ledit_Fillet.h','#define ROUNDED_MAX_TURN','LObject WriteRoundedOutline')
src += section('Ledit_Fillet.h','void PreserveTessellatedFillets','#define FILLET_SOURCE_PROPERTY')
src += '#include "Ledit_AHCutFillet.h"\n'
src += section('Ledit_ExperimentalAH.h','double AHClearance','LPoint AHSite')
src += section('Ledit_P2Bar.h','typedef struct','/* Only adjusted')
src += r"""
typedef int AHBuild;
typedef struct { int n; } AHSet;
enum { LBoolOp_GROW,LBoolOp_OR,LBoolOp_SUBTRACT };
static int calls;
static AHSet inside={3},outside={2};
int AHOperation(AHBuild *b, AHSet *set,int op,long amount,AHSet *mask) {
    switch(calls++) {
        case 0: assert(set==&inside && set->n==3 && op==LBoolOp_GROW && amount==3902 && !mask); break;
        case 1: assert(set==&inside && set->n==3 && op==LBoolOp_OR && !mask); break;
        case 2: assert(set==&outside && op==LBoolOp_GROW && amount==2302 && !mask); break;
        case 3: assert(set==&inside && op==LBoolOp_SUBTRACT && mask==&outside); break;
        default: assert(0);
    }
    return 1;
}
"""
src += section('Ledit_P2Bar.h','int BarMasks','/* Keep all scratch')
src += r"""
void point(LayoutOutline *s,double angle,double x,double y) {
    double u=round(x*cos(angle)-y*sin(angle))+725000;
    double v=round(x*sin(angle)+y*cos(angle))+725000;
    assert(OutlineAppend(s,OutlinePoint(u,v)));
}

void run(double angle,int irregular) {
    LayoutOutline frame={0},rounded={0};
    BarHole holes[3]={0};
    BarRules r={4600,3900,2300,4000,1850,0.6};
    point(&frame,angle,0,-30000);
    point(&frame,angle,90000,-30000);
    point(&frame,angle,90000,30000);
    point(&frame,angle,0,30000);
    for(int i=0;i<3;i++) {
        double x=i==0 ? 12000 : i==1 ? 36610 : -12610;
        LayoutOutline *s=&holes[i].shape;
        point(s,angle,x-10000,-8000);
        point(s,angle,x+10000,-8000);
        point(s,angle,x+10000,8000);
        if(!i && irregular) {
            point(s,angle,x+3000,8000);
            point(s,angle,x,4000);
            point(s,angle,x-3000,8000);
        }
        point(s,angle,x-10000,8000);
        assert(BarMeasure(&holes[i]));
        holes[i].inside=AHClearance(&frame,holes[i].center.x,holes[i].center.y)>=0;
        assert(holes[i].inside==(i<2));
    }
    DPoint original=holes[0].center;
    assert(!BarCheck(&frame,holes,3,&r));
    r.minimum=0.99;
    assert(BarAdjust(&frame,holes,3,0,&r)==0 && !holes[0].changed);
    r.minimum=0.60;
    assert(BarAdjust(&frame,holes,3,0,&r)==1 && holes[0].changed);
    assert(holes[0].shape.count==(irregular ? 7 : 4));
    DPoint shift=OutlineSubtract(holes[0].center,original);
    assert(shift.x*cos(angle)+shift.y*sin(angle)>0);
    if(angle>0) assert(fabs(shift.x)>1 && fabs(shift.y)>1);
    assert(BarAdjust(&frame,holes,3,1,&r)==1 && !holes[1].changed);
    assert(r.moved==1 && !r.relaxed);
    assert(BarNeighbors(holes,holes,3,0,&r));
    assert(BarCheck(&frame,holes,3,&r));
    assert(BarFilletContour(&frame,holes,3,&r,10,&rounded));
    assert(r.fits[0]==4 && !r.recovered);
    assert(RollingFit(&rounded,4000,10+sqrt(2.)) && BarCheck(&rounded,holes,3,&r));
    for(int i=0;i<3;i++) FreeLayoutOutline(&holes[i].shape);
    FreeLayoutOutline(&frame);
    FreeLayoutOutline(&rounded);
}

int main(void) {
    BarRules rules={4600,3900,2300,4000,1850,.6};
    AHBuild b=0;
    assert(BarMasks(&b,&inside,&outside,&rules) && calls==4);
    calls=0; outside.n=0;
    assert(BarMasks(&b,&inside,&outside,&rules) && calls==2);
    for(int i=0;i<2;i++) {
        run(0,i);
        run(M_PI/6,i);
        run(M_PI/4,i);
    }
    puts("P2 BAR geometry checks passed");
}
"""
with tempfile.TemporaryDirectory() as tmp:
    source = Path(tmp, 'bar.c')
    source.write_text(src)
    exe = str(source.with_suffix('.exe'))
    cc = os.environ.get('CC','cc')
    compiler = [cc,'cc'] if Path(cc).stem=='zig' else [cc]
    subprocess.run(compiler+['-std=gnu11','-O2','-I',str(root),str(source),'-lm','-o',exe],check=True)
    subprocess.run([exe],check=True)
