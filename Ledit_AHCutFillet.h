/* Local fillets for boolean results. Never infer a sharp polygon from the
   surviving AH/P2 arcs. Only changes of edge ownership are new corners. */
#ifndef LEDIT_AH_CUT_FILLET_H
#define LEDIT_AH_CUT_FILLET_H

enum { AHTierCount=5 };

void AHFilletRadii(double mainRadius, double minimum, double *radii)
{
    int i;
    for (i=0;i<AHTierCount;i++)
        radii[i]=mainRadius-(mainRadius-minimum)*i/(AHTierCount-1);
}

typedef struct {
    SampledFillet arc;
    DPoint from,to;
    double start, end;
    int valid, cost, previous;
} AHCandidate;

typedef struct {
    AHCandidate option[AHTierCount];
    int chosen;
} AHCut;

int AHOnMask(const LayoutOutline *mask, DPoint a, DPoint b)
{
    if (!mask) return 0;
    DPoint mid=OutlinePoint((a.x+b.x)/2,(a.y+b.y)/2);
    int i,j;
    for (i=0,j=mask->count-1;i<mask->count;j=i++) {
        DPoint p=mask->points[j],q=mask->points[i];
        if (mid.x<fmin(p.x,q.x)-1 || mid.x>fmax(p.x,q.x)+1 ||
            mid.y<fmin(p.y,q.y)-1 || mid.y>fmax(p.y,q.y)+1) continue;
        DPoint v=OutlineSubtract(q,p);
        double length=hypot(v.x,v.y);
        /* Boolean intersections snap to the database grid. Test both ends
           against the supporting line, including merged collinear edges. */
        if (length>0 && fabs(OutlineCross(v,OutlineSubtract(a,p)))<=length &&
                        fabs(OutlineCross(v,OutlineSubtract(b,p)))<=length) return 1;
    }
    return 0;
}

double AHContactIndex(const LayoutOutline *s, int edge, DPoint point)
{
    DPoint a=s->points[edge],v=OutlineSubtract(s->points[(edge+1)%s->count],a);
    return edge+fmax(0,fmin(1,OutlineDot(OutlineSubtract(point,a),v)/OutlineDot(v,v)));
}

/* Choose the least total downgrade on a closed loop. A contact position is
   an edge index plus the fraction along that edge. Unwrap across index 0. */
int AHJoinFits(AHCandidate *left, AHCandidate *right, int wrap, double step)
{
    if (left->end>right->start+wrap+1e-9) return 0;
    double gap=OutlineDistance(left->to,right->from);
    return gap<1e-7 || gap>=step;
}

int AHChooseRadii(AHCut *cuts, int count, int vertices, double step)
{
    int first,i,j,k,best=INT_MAX;
    for (first=0;first<AHTierCount;first++) {
        if (!cuts[0].option[first].valid) continue;
        for (i=0;i<count;i++) for (j=0;j<AHTierCount;j++) {
            AHCandidate *cur=&cuts[i].option[j];
            cur->cost=INT_MAX;
            if (!cur->valid) continue;
            if (!i) {
                if (j==first) cur->cost=j;
                continue;
            }
            for (k=0;k<AHTierCount;k++) {
                AHCandidate *prev=&cuts[i-1].option[k];
                if (prev->cost!=INT_MAX && prev->cost+j<cur->cost && AHJoinFits(prev,cur,0,step)) {
                    cur->cost=prev->cost+j;
                    cur->previous=k;
                }
            }
        }
        for (j=0;j<AHTierCount;j++) {
            AHCandidate *last=&cuts[count-1].option[j];
            if (last->cost>=best || !AHJoinFits(last,&cuts[0].option[first],vertices,step)) continue;
            best=last->cost;
            k=j;
            for (i=count-1;i>=0;i--) {
                cuts[i].chosen=k;
                k=cuts[i].option[k].previous;
            }
        }
        if (!best) break;
    }
    return best!=INT_MAX;
}

/* Mask edges and boolean output may have different chord endpoints.
   A transition on a nearly smooth chord beside a strong turn is usually
   the snapped neighbor of the actual intersection, not another corner. */
int AHCutTip(const LayoutOutline *s, int i, const int *owner, int geometryOnly)
{
    int n=s->count,prev=(i+n-1)%n,next=(i+1)%n;
    double turn=fabs(FilletTurnAt(s,i));
    if (turn>=M_PI/18) return 1;
    if (geometryOnly || owner[prev]==owner[i] || turn<1e-5) return 0;
    return fabs(FilletTurnAt(s,prev))<M_PI/18 && fabs(FilletTurnAt(s,next))<M_PI/18;
}

int AHTryLocalFillets(LayoutOutline *s, const LayoutOutline *limit, const LayoutOutline *flaps,
                   int flapCount, const double *radii, double minimumStep,
                   LayoutOutline *out, int *fits, int geometryOnly)
{
    int n=s->count,i,j,k,count=0,status=-1;
    double step=minimumStep+sqrt(2.0);
    int *owner=calloc(n,sizeof(*owner));
    AHCut *cuts=NULL;
    FilletSupport *supports=NULL;
    if (!owner) return -1;
    for (i=0;!geometryOnly && i<n;i++) {
        DPoint a=s->points[i],b=s->points[(i+1)%n];
        if (AHOnMask(limit,a,b)) owner[i]=1;
        for (j=0;j<flapCount;j++)
            if (AHOnMask(&flaps[j],a,b)) { owner[i]=2+j; break; }
    }
    for (i=0;i<n;i++) {
        int prev=(i+n-1)%n;
        if (AHCutTip(s,i,owner,geometryOnly)) {
            s->smooth[i]=FILLET_SUPPORT_JOIN;
            count++;
        } else if (!owner[i] && !owner[prev]) {
            /* Let the search reach the flat from a partially cut arc,
               while protecting the uncut corner at the other end. */
            double a=OutlineDistance(s->points[prev],s->points[i]);
            double b=OutlineDistance(s->points[i],s->points[(i+1)%n]);
            if (fmax(a,b)>4*sqrt(radii[0]) && fmax(a,b)>3*fmin(a,b))
                s->smooth[i]=FILLET_SUPPORT_FLAT;
        }
    }
    if (!count) { status=geometryOnly ? 0 : 2; goto cleanup; }
    cuts=calloc(count,sizeof(*cuts));
    supports=malloc(2*n*sizeof(*supports));
    if (!cuts || !supports) goto cleanup;
    k=0;
    for (i=0;i<n;i++) {
        if (!AHCutTip(s,i,owner,geometryOnly)) continue;
        for (j=0;j<AHTierCount;j++) {
            double r=radii[j];
            AHCandidate *c=&cuts[k].option[j];
            SampledFillet *arc=&c->arc;
            if (j && r==radii[j-1]) continue;
            if (!FindSampledFillet(s,i,r,step,supports,supports+n,arc)) continue;
            c->from=OutlineArcPoint(arc->center,r,arc->startAngle);
            c->to=OutlineArcPoint(arc->center,r,arc->startAngle+arc->sweep);
            c->start=AHContactIndex(s,arc->incomingEdge,c->from);
            c->end=AHContactIndex(s,arc->outgoingEdge,c->to);
            if (arc->incomingEdge>=i) c->start-=n;
            if (arc->outgoingEdge<i) c->end+=n;
            c->valid=1;
        }
        k++;
    }
    status=0;
    if (!AHChooseRadii(cuts,count,n,step)) goto cleanup;
    for (i=0;i<count;i++) {
        AHCut *next=&cuts[(i+1)%count];
        AHCandidate *c=&cuts[i].option[cuts[i].chosen],*d=&next->option[next->chosen];
        SampledFillet arc=c->arc;
        double r=radii[cuts[i].chosen],chord=SampledArcStep(r,step,arc.sweep);
        if (!OutlineAppendArc(out,arc.center,r,arc.startAngle,arc.sweep,chord,0,1)) {
            status=-1;
            goto cleanup;
        }
        DPoint end=out->points[out->count-1];
        DPoint start=d->from;
        double stop=d->start+(i+1==count ? n : 0);
        for (j=(int)floor(c->end)+1;j<stop;j++) {
            DPoint p=s->points[j%n];
            if (OutlineDistance(end,p)<step || OutlineDistance(start,p)<step) continue;
            if (!OutlineAppend(out,p)) { status=-1; goto cleanup; }
        }
    }
    CloseLayoutOutline(out);
    out->twiceArcArea=0;
    if (!ValidateRoundedOutline(out,minimumStep,0) || RollingOrientation(s)!=RollingOrientation(out)) goto cleanup;
    for (i=0;i<count;i++) fits[cuts[i].chosen]++;
    status=1;
cleanup:
    free(owner);
    free(cuts);
    free(supports);
    return status;
}

/* Return -1 for allocation errors, 0 for an unfit fragment, 1 for a
   successful splice and 2 when there is no new corner to round. Keep
   temporary support locks out of the next attempt and the source. */
int AHLocalFillets(LayoutOutline *s, const LayoutOutline *limit, const LayoutOutline *flaps,
                   int flapCount, const double *radii, double minimumStep,
                   LayoutOutline *out, int *fits)
{
    LayoutOutline work=*s;
    work.smooth=malloc(s->count);
    if (!work.smooth) return -1;
    int pass,status=0;
    for (pass=0;pass<2 && !status;pass++) {
        memcpy(work.smooth,s->smooth,s->count);
        out->count=0;
        out->twiceArcArea=0;
        status=AHTryLocalFillets(&work,limit,flaps,flapCount,radii,minimumStep,
                                 out,fits,pass);
    }
    free(work.smooth);
    return status;
}

/* A general fit can resample a long arc. Outside the cut neighborhoods,
   require the two polylines to agree to grid precision in both directions. */
int AHUnchangedAwayFromCuts(const LayoutOutline *a, const LayoutOutline *b,
                            const DPoint *tips, int count, double reach)
{
    int i,j,cursor=0;
    for (i=0;i<a->count;i++) {
        DPoint p=a->points[i];
        for (j=0;j<count;j++)
            if (OutlineDistance(p,tips[j])<=reach) break;
        if (j<count) continue;
        for (j=0;j<b->count;j++) {
            int edge=(cursor+j)%b->count;
            DPoint start=b->points[edge],end=b->points[(edge+1)%b->count];
            DPoint v=OutlineSubtract(end,start);
            double length2=OutlineDot(v,v);
            if (length2<=0) continue;
            double t=fmax(0,fmin(1,OutlineDot(OutlineSubtract(p,start),v)/length2));
            if (OutlineDistance(p,OutlinePoint(start.x+t*v.x,start.y+t*v.y))<=1.5) {
                cursor=edge;
                break;
            }
        }
        if (j==b->count) return 0;
    }
    return 1;
}

/* Use the existing contour solver on the actual cut result, bypassing
   ResolveFilletInput: restoring the original sharp hexagon here would
   also replace its untouched corner radii. */
int AHRecoverFillets(const LayoutOutline *input, const double *radii, double minStep,
                     LayoutOutline *out, int *fits)
{
    int i,count=0,tier,status=0;
    DPoint *tips=malloc(input->count*sizeof(*tips));
    if (!tips) return -1;
    for (i=0;i<input->count;i++)
        if (fabs(FilletTurnAt(input,i))>=M_PI/18) tips[count++]=input->points[i];
    double step=minStep+sqrt(2.0);
    for (tier=0;count && tier<AHTierCount;tier++) {
        double r=radii[tier],applied=0;
        if (tier && r==radii[tier-1]) continue;
        out->count=0;
        out->twiceArcArea=0;
        if (!RoundFilletContour(input,out,r,minStep,step,&applied) ||
            !ValidateRoundedOutline(out,minStep,0) ||
            RollingOrientation(input)!=RollingOrientation(out) ||
            !RollingFit(out,r,step) ||
            !AHUnchangedAwayFromCuts(input,out,tips,count,2*r) ||
            !AHUnchangedAwayFromCuts(out,input,tips,count,2*r)) continue;
        fits[tier]+=count;
        status=1;
        break;
    }
    free(tips);
    return status;
}
#endif
