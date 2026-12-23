/* Build a separate AH + P2 BAR assembly. The selected polygon is only
   a construction outline, including when it is on GDS 50 itself. */
#ifndef LEDIT_P2_BAR_H
#define LEDIT_P2_BAR_H

typedef struct {
    LayoutOutline shape;
    DPoint center,lo,hi;
    int inside,changed;
} BarHole;

typedef struct {
    double gap,inner,outer,radius,minRadius,minimum;
    int moved,relaxed,inside,recovered,fits[AHTierCount];
} BarRules;

int BarMeasure(BarHole *h)
{
    LayoutOutline *s=&h->shape;
    CloseLayoutOutline(s);
    if (s->count<3) return 0;
    DPoint base=s->points[0];
    h->lo=h->hi=base;
    double area=0,x=0,y=0;
    int i;
    for (i=1;i<s->count;i++) {
        DPoint p=s->points[i];
        h->lo.x=fmin(h->lo.x,p.x);
        h->lo.y=fmin(h->lo.y,p.y);
        h->hi.x=fmax(h->hi.x,p.x);
        h->hi.y=fmax(h->hi.y,p.y);
        DPoint a=OutlineSubtract(s->points[i-1],base),b=OutlineSubtract(p,base);
        double cross=OutlineCross(a,b);
        area+=cross;
        x+=cross*(a.x+b.x);
        y+=cross*(a.y+b.y);
    }
    if (fabs(area)<1) return 0;
    h->center=OutlinePoint(base.x+x/(3*area),base.y+y/(3*area));
    return 1;
}

int BarApart(BarHole *a, BarHole *b, double d)
{
    return a->lo.x>b->hi.x+d || b->lo.x>a->hi.x+d ||
           a->lo.y>b->hi.y+d || b->lo.y>a->hi.y+d;
}

/* Test all contour segments, including short edges left by Flap cuts.
   Projections in both directions are needed for a long edge facing a tip. */
int BarEdgeGap(LayoutOutline *a, LayoutOutline *b, double d)
{
    int i,j;
    for (i=0;i<a->count;i++) {
        DPoint p=a->points[i],q=a->points[(i+1)%a->count];
        double left=fmin(p.x,q.x)-d,right=fmax(p.x,q.x)+d;
        double low=fmin(p.y,q.y)-d,high=fmax(p.y,q.y)+d;
        for (j=0;j<b->count;j++) {
            DPoint u=b->points[j],v=b->points[(j+1)%b->count];
            if ((u.x<left && v.x<left) || (u.x>right && v.x>right) ||
                (u.y<low && v.y<low) || (u.y>high && v.y>high)) continue;
            if (FilletSegmentsIntersect(p,q,u,v) ||
                OutlineDistance(p,RollingNearest(p,u,v))<d ||
                OutlineDistance(q,RollingNearest(q,u,v))<d ||
                OutlineDistance(u,RollingNearest(u,p,q))<d ||
                OutlineDistance(v,RollingNearest(v,p,q))<d) return 0;
        }
    }
    return 1;
}

int BarContains(LayoutOutline *s, BarHole *h)
{
    DPoint p=h->shape.points[0];
    return AHClearance(s,p.x,p.y)>0;
}

int BarNeighbors(BarHole *trial, BarHole *holes, int count, int index, BarRules *rules)
{
    int i;
    for (i=0;i<count;i++) {
        BarHole *other=&holes[i];
        double d=other->inside ? rules->gap : fmax(rules->gap,rules->inner+rules->outer+4);
        if (i==index || BarApart(trial,other,d)) continue;
        if (!BarEdgeGap(&trial->shape,&other->shape,d) || BarContains(&trial->shape,other)
            || BarContains(&other->shape,trial)) return 0;
    }
    return 1;
}

DPoint BarFoot(LayoutOutline *guide, DPoint p)
{
    double best=HUGE_VAL;
    DPoint foot=p;
    int i;
    for (i=0;i<guide->count;i++) {
        DPoint q=RollingNearest(p,guide->points[i],guide->points[(i+1)%guide->count]);
        double d=OutlineDistance(p,q);
        if (d<best) { best=d; foot=q; }
    }
    return foot;
}

/* Search around the inward normal, keeping the largest feasible scale.
   Rebuild every trial from the original samples to avoid cumulative drift. */
int BarAdjust(LayoutOutline *guide, BarHole *holes, int count, int index, BarRules *rules)
{
    BarHole *h=&holes[index],test={0};
    DPoint c=h->center,foot=BarFoot(guide,c);
    double depth=OutlineDistance(c,foot),angle=atan2(c.y-foot.y,c.x-foot.x);
    double half=fmax(h->hi.x-h->lo.x,h->hi.y-h->lo.y)/2;
    double target=rules->inner+2;
    if (depth>target+OutlineDistance(h->lo,h->hi)+rules->outer) return 1;
    if (BarContains(guide,h) && BarEdgeGap(&h->shape,guide,target) &&
        BarNeighbors(h,holes,count,index,rules)) return 1;

    int pass,t,i,j,k;
    for (pass=0;pass<2;pass++) {
        for (t=1;t<=20;t++) {
            double scale=1-(1-rules->minimum)*t/20;
            double shift=half*(1-scale);
            for (j=0;j<4;j++) for (k=0;k<=6;k++) {
                double turn=(k%2 ? 1 : -1)*((k+1)/2)*M_PI/9;
                double distance=shift*(4-j)/4;
                double dx=round(distance*cos(angle+turn)),dy=round(distance*sin(angle+turn));
                if (!dx && !dy) continue;
                DPoint moved=OutlinePoint(c.x+dx,c.y+dy);
                if (AHClearance(guide,moved.x,moved.y)<=depth) continue;
                test.shape.count=0;
                for (i=0;i<h->shape.count;i++) {
                    DPoint v=OutlineSubtract(h->shape.points[i],c);
                    if (!OutlineAppend(&test.shape,OutlinePoint(round(moved.x+scale*v.x),
                                                               round(moved.y+scale*v.y)))) {
                        FreeLayoutOutline(&test.shape);
                        return -1;
                    }
                }
                if (!BarMeasure(&test) ||
                    (!pass && (!BarContains(guide,&test) || !BarEdgeGap(&test.shape,guide,target))) ||
                    !BarNeighbors(&test,holes,count,index,rules) ||
                    !RoundedOutlineIsSimple(&test.shape)) continue;
                FreeLayoutOutline(&h->shape);
                *h=test;
                h->inside=h->changed=1;
                rules->moved++;
                rules->relaxed+=pass;
                return 1;
            }
        }
    }
    FreeLayoutOutline(&test.shape);
    return 0;
}

int BarCheck(LayoutOutline *bar, BarHole *holes, int count, BarRules *rules)
{
    int i;
    BarHole bounds={0};
    bounds.shape=*bar;
    if (!BarMeasure(&bounds)) return 0;
    for (i=0;i<count;i++) {
        BarHole *h=&holes[i];
        if (!h->inside && BarApart(h,&bounds,rules->outer)) continue;
        if (!h->inside && BarContains(&h->shape,&bounds)) return 0;
        if (BarContains(bar,h)!=h->inside ||
            !BarEdgeGap(&h->shape,bar,h->inside ? rules->inner : rules->outer)) return 0;
    }
    return 1;
}

/* Round the P2 BAR contour using the same five radius tiers as Build_AH_Quarter:
   try per-corner local fillets first, then recover with full-contour filleting
   from max radius down to min radius, checking hole clearances at each step. */
int BarFilletContour(LayoutOutline *raw, BarHole *holes, int count,
                     BarRules *rules, double minStep, LayoutOutline *rounded)
{
    double radii[AHTierCount];
    double step = minStep + sqrt(2.0);
    AHFilletRadii(rules->radius, rules->minRadius, radii);
    memset(rules->fits, 0, sizeof(rules->fits));
    rules->recovered = 0;

    int local = AHLocalFillets(raw, NULL, NULL, 0, radii, minStep, rounded, rules->fits);
    if (local < 0) return 0;
    if (local == 1 && BarCheck(rounded, holes, count, rules)) return 1;
    if (local == 2 && ValidateRoundedOutline(raw, minStep, 0) && BarCheck(raw, holes, count, rules)) {
        int i;
        rounded->count = 0;
        rounded->twiceArcArea = 0;
        for (i = 0; i < raw->count; i++)
            if (!OutlineAppend(rounded, raw->points[i])) return 0;
        CloseLayoutOutline(rounded);
        return 1;
    }

    memset(rules->fits, 0, sizeof(rules->fits));
    int tier, corners = 0, i;
    for (i = 0; i < raw->count; i++)
        if (fabs(FilletTurnAt(raw, i)) >= M_PI/18) corners++;
    for (tier = 0; tier < AHTierCount; tier++) {
        double r = radii[tier], applied = 0;
        if (tier && r == radii[tier-1]) continue;
        rounded->count = 0;
        rounded->twiceArcArea = 0;
        if (!RoundFilletContour(raw, rounded, r, minStep, step, &applied) ||
            !ValidateRoundedOutline(rounded, minStep, 0) ||
            RollingOrientation(raw) != RollingOrientation(rounded) ||
            !RollingFit(rounded, r, step) ||
            !BarCheck(rounded, holes, count, rules)) continue;
        rules->fits[tier] += corners ? corners : 1;
        rules->recovered = 1;
        return 1;
    }
    return 0;
}

/* Only adjusted inside holes contribute material. No guide operand. */
int BarMasks(AHBuild *b, AHSet *inside, AHSet *outside, BarRules *rules)
{
    if (!inside->n || !AHOperation(b,inside,LBoolOp_GROW,(long)rules->inner+2,NULL) ||
        !inside->n || !AHOperation(b,inside,LBoolOp_OR,0,NULL) || !inside->n) return 0;
    if (!outside->n) return 1;
    return AHOperation(b,outside,LBoolOp_GROW,(long)rules->outer+2,NULL) && outside->n &&
           AHOperation(b,inside,LBoolOp_SUBTRACT,0,outside) && inside->n;
}

/* Keep all scratch operands on 33. AHOperation uses an empty 50 as its
   temporary result layer. Only handles from the requested sets are used. */
int BarRun(AHBuild *b, LCell source, LObject frame, LayoutOutline *guide,
           BarRules *rules, char *error)
{
    AHSet all={0},bar={0},outside={0};
    BarHole *holes=NULL;
    LayoutOutline raw={0},rounded={0};
    LCell work=b->cells[AHWork];
    int i,n=0,ok=0;
    strcpy(error,"Cannot read polygons on 50/0 in this cell hierarchy.");
    b->ignoredGuide=frame;
    if (!AHReadMask(b,source,b->ah,&all)) goto done;
    n=all.n;
    holes=calloc(n,sizeof(*holes));
    if (!holes) goto done;
    for (i=0;i<n;i++) {
        BarHole *h=&holes[i];
        if (!ReadLayoutOutline(all.v[i],&h->shape,0,0.5,0) || !BarMeasure(h)) goto done;
        h->inside=AHClearance(guide,h->center.x,h->center.y)>=0;
        rules->inside+=h->inside;
    }
    if (!rules->inside) {
        strcpy(error,"No 50/0 area centroids inside the selected polygon.");
        goto done;
    }
    for (i=0;i<n;i++) if (holes[i].inside) {
        int status=BarAdjust(guide,holes,n,i,rules);
        if (status<=0) {
            double unit=LFile_IntUtoMicrons(LCell_GetFile(source),1);
            snprintf(error,300,"Cannot fit AH near (%.3f, %.3f) um. Check the guide, gap or minimum scale.",
                     holes[i].center.x*unit,holes[i].center.y*unit);
            goto done;
        }
    }
    strcpy(error,"Unable to write AH.");
    BarHole bounds={0};
    for (i=0;i<n;i++) {
        BarHole *h=&holes[i];
        LObject obj=all.v[i];
        if (h->changed) obj=WriteRoundedOutline(work,b->guide,&h->shape);
        if (!obj || !LObject_Copy(b->cells[AHInside],b->ah,obj)) goto done;
        if (!h->inside) continue;
        if (!bar.n) { bounds.lo=h->lo; bounds.hi=h->hi; }
        bounds.lo.x=fmin(bounds.lo.x,h->lo.x);
        bounds.lo.y=fmin(bounds.lo.y,h->lo.y);
        bounds.hi.x=fmax(bounds.hi.x,h->hi.x);
        bounds.hi.y=fmax(bounds.hi.y,h->hi.y);
        if (!AHAdd(&bar,obj)) goto done;
    }
    strcpy(error,"P2 BAR boolean operation failed or the outside mask removed the entire BAR.");
    for (i=0;i<n;i++)
        if (!holes[i].inside && !BarApart(&holes[i],&bounds,rules->inner+rules->outer+4) &&
            !AHAdd(&outside,all.v[i])) goto done;
    if (!BarMasks(b,&bar,&outside,rules)) goto done;

    double step=RoundedMinimumPointSpacing(LCell_GetFile(source));
    int fit=AHContour(&bar,&raw) &&
            BarFilletContour(&raw,holes,n,rules,step,&rounded);
    strcpy(error,"Could not create P2 BAR or its assembly.");
    if (fit) {
        if (!WriteRoundedOutline(b->cells[AHP2],b->p2,&rounded)) goto done;
    } else {
        /* Preserve every disconnected piece for inspection. */
        for (i=0;i<bar.n;i++)
            if (!LObject_Copy(b->cells[AHP2],b->p2,bar.v[i])) goto done;
    }
    LMagnification mag={1,1};
    for (i=0;i<2;i++)
        if (!LInstance_New_Ex99(b->cells[AHAssembly],b->cells[i ? AHP2 : AHInside],
                                LTransform_Set_Ex99(0,0,0,mag),LPoint_Set(1,1),LPoint_Set(0,0))) goto done;
    ok=fit ? 1 : 2;
done:
    if (holes) for (i=0;i<n;i++) FreeLayoutOutline(&holes[i].shape);
    free(holes);
    free(all.v);
    free(bar.v);
    free(outside.v);
    FreeLayoutOutline(&raw);
    FreeLayoutOutline(&rounded);
    return ok;
}

void BuildP2Bar(void)
{
    LCell source=LCell_GetVisible();
    if (!source) return;
    LFile file=LCell_GetFile(source);
    LSelection selection=LSelection_GetList();
    LObject frame=selection ? LSelection_GetObject(selection) : NULL;
    if (!frame || LSelection_GetNext(selection) || LObject_GetShape(frame)!=LPolygon) {
        LDialog_AlertBox("Select one closed guide polygon on any layer.");
        return;
    }
    AHBuild b={0};
    b.ah=LLayer_FindGDS(file,50,0);
    b.guide=b.p2=LLayer_FindGDS(file,33,0);
    if (!b.ah || !b.p2 || b.ah==b.p2) {
        LDialog_AlertBox("Need distinct GDS 50/0 and 33/0 layers.");
        return;
    }
    LDialogItem fields[]={{"Hole gap (um)","4.6"},{"Inside AH to P2 (um)","3.9"},
                          {"Outside AH to P2 (um)","2.3"},{"P2 corner radius (um)","4"},
                          {"Minimum corner radius (um)","1.85"},{"Minimum AH scale (%)","60"}};
    if (!LDialog_MultiLineInputBox("Experimental P2 BAR",fields,6)) return;
    LCoord d[5];
    int i;
    for (i=0;i<5;i++) if (!ReadLayoutDistance(file,fields[i].value,&d[i]) || d[i]<1) break;
    char *end;
    double scale=strtod(fields[5].value,&end)/100;
    if (i<5 || *end || d[4]>d[3] || !(scale>0 && scale<1)) {
        LDialog_AlertBox("Use positive distances, 0 < minimum corner radius <= corner radius, and a minimum scale between 0 and 100 percent.");
        return;
    }
    BarRules rules={0};
    rules.gap=d[0];
    rules.inner=d[1];
    rules.outer=d[2];
    rules.radius=d[3];
    rules.minRadius=d[4];
    rules.minimum=scale;
    LayoutOutline guide={0};
    if (!ReadLayoutOutline(frame,&guide,0,0.5,0)) {
        FreeLayoutOutline(&guide);
        LDialog_AlertBox("Cannot read guide.");
        return;
    }
    CloseLayoutOutline(&guide);
    if (guide.count<3 || !OutlineArea(&guide) || !RoundedOutlineIsSimple(&guide)) {
        FreeLayoutOutline(&guide);
        LDialog_AlertBox("Guide must have positive area and no self intersections.");
        return;
    }
    int slots[]={AHInside,AHP2,AHAssembly,AHWork};
    const char *names[]={"AH","P2","Result","Scratch","Review"};
    char name[64],error[320]="Cannot create P2 BAR cells.",message[480];
    int run,ok=0;
    for (run=1;run<=9999;run++) {
        for (i=0;i<5;i++) {
            snprintf(name,sizeof(name),"XBAR%d_%s",run,names[i]);
            if (LCell_Find(file,name)) break;
        }
        if (i==5) break;
    }
    if (run<=9999) {
        for (i=0;i<4;i++) {
            snprintf(name,sizeof(name),"XBAR%d_%s",run,names[i]);
            b.cells[slots[i]]=LCell_New(file,name);
            if (!b.cells[slots[i]]) break;
        }
        if (i==4) ok=BarRun(&b,source,frame,&guide,&rules,error);
    }
    FreeLayoutOutline(&guide);
    if (ok==2) {
        snprintf(name,sizeof(name),"XBAR%d_Review",run);
        if (LCell_SetName(file,b.cells[AHAssembly],name)!=LStatusOK) {
            strcpy(error,"Cannot name review cell.");
            ok=0;
        }
    }
    int failed=0;
    for (i=3;i>=(ok ? 3 : 0);i--)
        if (b.cells[slots[i]] && LCell_Delete(b.cells[slots[i]])!=LStatusOK) failed++;
    if (ok==1) snprintf(message,sizeof(message),
        "XBAR%d_Result: %d inside, %d adjusted, %d needed extra room.\nRounded BAR passed spacing checks.\n"
        "Fits by radius (max to min): %d / %d / %d / %d / %d. Recovered: %d. Cleanup failures: %d.",
        run,rules.inside,rules.moved,rules.relaxed,
        rules.fits[0],rules.fits[1],rules.fits[2],rules.fits[3],rules.fits[4],rules.recovered,failed);
    else if (ok==2) snprintf(message,sizeof(message),
        "XBAR%d_Review: %d inside, %d adjusted, %d needed extra room.\n"
        "REVIEW ONLY: unrounded P2 saved. Check connectivity, radius and spacing.\nCleanup failures: %d.",
        run,rules.inside,rules.moved,rules.relaxed,failed);
    else snprintf(message,sizeof(message),"%s Cleanup failures: %d.",error,failed);
    LDialog_AlertBox(message);
}
#endif
