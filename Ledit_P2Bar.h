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
    double gap,inner,outer,radius,minRadius,shrink;
    int moved,relaxed,inside,recovered,fits[AHTierCount];
    char join[128];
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
        double d=other->inside ? rules->gap : fmax(rules->gap,rules->inner+rules->outer+16);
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

/* Classify against the original layout before shrinking any hole. */
int BarNeedsAdjustment(BarHole *holes, int count, int index, BarRules *rules)
{
    return holes[index].inside && !BarNeighbors(&holes[index],holes,count,index,rules);
}

/* Translate the inset contour without changing its size or vertex spacing. */
int BarAdjust(LayoutOutline *guide, BarHole *holes, int count, int index, BarRules *rules)
{
    BarHole *h=&holes[index],test={0};
    DPoint c=h->center,foot=BarFoot(guide,c);
    double depth=AHClearance(guide,c.x,c.y),angle=atan2(c.y-foot.y,c.x-foot.x);
    double target=rules->inner+12;
    int pass,i,j,k;
    if (depth<0) angle+=M_PI;
    for (pass=0;pass<2;pass++) {
        for (j=0;j<=8;j++) for (k=0;k<=(j ? 6 : 0);k++) {
            double turn=(k%2 ? 1 : -1)*((k+1)/2)*M_PI/9;
            double distance=rules->shrink*j/8;
            double dx=round(distance*cos(angle+turn)),dy=round(distance*sin(angle+turn));
            double clearance=AHClearance(guide,c.x+dx,c.y+dy);
            if (clearance<0 || (j && clearance<=depth)) continue;
            test.shape.count=0;
            for (i=0;i<h->shape.count;i++) {
                DPoint v=h->shape.points[i];
                if (!OutlineAppend(&test.shape,OutlinePoint(v.x+dx,v.y+dy))) {
                    FreeLayoutOutline(&test.shape);
                    return -1;
                }
            }
            if (!BarMeasure(&test) ||
                (!pass && (!BarContains(guide,&test) || !BarEdgeGap(&test.shape,guide,target))) ||
                !BarNeighbors(&test,holes,count,index,rules)) continue;
            FreeLayoutOutline(&h->shape);
            *h=test;
            h->inside=h->changed=1;
            rules->moved++;
            rules->relaxed+=pass;
            return 1;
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

static int BarInsertVertex(LayoutOutline *s, int afterEdge, DPoint p)
{
    if (!OutlineAppend(s, p)) return 0;
    int pos = afterEdge + 1;
    int tail = s->count - 1 - pos;
    if (tail > 0) {
        memmove(s->points + pos + 1, s->points + pos, (size_t)tail * sizeof(DPoint));
        memmove(s->smooth + pos + 1, s->smooth + pos, (size_t)tail);
    }
    s->points[pos] = p;
    s->smooth[pos] = 0;
    return 1;
}

/* L-Edit encodes closed voids as reversed loops reached over doubled
   edges, including branching/nested trees of slits with T-junctions.
   Re-clean collinear/spur vertices and split staggered opposite overlaps
   on every iteration so the whole void tree peels cleanly leaf-by-leaf. */
int BarFillVoids(LayoutOutline *s)
{
    double sign = RollingOrientation(s);
    int i, j, k, n;
    for (;;) {
        /* 1. Drop duplicates, forward collinear subdivisions, and collapsed
           180-degree spurs created when child voids are removed. */
        i = 0;
        int unchanged = 0;
        while (s->count > 3 && unchanged < s->count) {
            n = s->count;
            DPoint prev = s->points[(i + n - 1) % n];
            DPoint p = s->points[i];
            DPoint next = s->points[(i + 1) % n];
            DPoint u = OutlineSubtract(p, prev);
            DPoint v = OutlineSubtract(next, p);
            int dup = (p.x == prev.x && p.y == prev.y);
            int colin = (OutlineCross(u, v) == 0 && OutlineDot(u, v) > 0);
            int spur = (prev.x == next.x && prev.y == next.y);
            if (dup || colin || spur) {
                memmove(s->points + i, s->points + i + 1, (size_t)(n - i - 1) * sizeof(DPoint));
                memmove(s->smooth + i, s->smooth + i + 1, (size_t)(n - i - 1));
                s->count--;
                if (spur && s->count > 3) {
                    int rm = i % s->count;
                    memmove(s->points + rm, s->points + rm + 1, (size_t)(s->count - rm - 1) * sizeof(DPoint));
                    memmove(s->smooth + rm, s->smooth + rm + 1, (size_t)(s->count - rm - 1));
                    s->count--;
                }
                i = (i + s->count - 1) % s->count;
                unchanged = 0;
            } else {
                i = (i + 1) % n;
                unchanged++;
            }
        }

        /* 2. Find an exact reversed bridge edge a->b paired with b->a. */
        n = s->count;
        for (i = 0; i < n; i++) {
            DPoint a = s->points[i], b = s->points[(i + 1) % n];
            for (j = i + 2; j < n; j++) {
                DPoint c = s->points[j], d = s->points[(j + 1) % n];
                if (a.x == d.x && a.y == d.y && b.x == c.x && b.y == c.y) break;
            }
            if (j < n) break;
        }

        /* 3. If no exact pair exists, split staggered collinear opposite edges
           (e.g. a shared T-junction where one side is one long edge). */
        if (i == n) {
            int split = 0;
            for (i = 0; i < n && !split; i++) {
                DPoint a = s->points[i], b = s->points[(i + 1) % n];
                DPoint ab = OutlineSubtract(b, a);
                double len2 = OutlineDot(ab, ab);
                if (len2 <= 0) continue;
                for (j = i + 2; j < n && !split; j++) {
                    DPoint c = s->points[j], d = s->points[(j + 1) % n];
                    DPoint cd = OutlineSubtract(d, c);
                    if (OutlineCross(ab, cd) != 0 || OutlineDot(ab, cd) >= 0) continue;
                    if (OutlineCross(ab, OutlineSubtract(c, a)) != 0) continue;
                    double tc = OutlineDot(OutlineSubtract(c, a), ab);
                    double td = OutlineDot(OutlineSubtract(d, a), ab);
                    if (tc > 0 && tc < len2) {
                        if (!BarInsertVertex(s, i, c)) return 0;
                        split = 1;
                    } else if (td > 0 && td < len2) {
                        if (!BarInsertVertex(s, i, d)) return 0;
                        split = 1;
                    } else {
                        double cd2 = OutlineDot(cd, cd);
                        double ta = OutlineDot(OutlineSubtract(a, c), cd);
                        double tb = OutlineDot(OutlineSubtract(b, c), cd);
                        if (ta > 0 && ta < cd2) {
                            if (!BarInsertVertex(s, j, a)) return 0;
                            split = 1;
                        } else if (tb > 0 && tb < cd2) {
                            if (!BarInsertVertex(s, j, b)) return 0;
                            split = 1;
                        }
                    }
                }
            }
            if (split) continue;
            break;
        }

        double area = 0;
        for (k = i + 1; k < j; k++)
            area += OutlineCross(OutlineSubtract(s->points[k], s->points[i]),
                                 OutlineSubtract(s->points[k + 1], s->points[i]));
        if (area * sign < 0) {
            /* Keep the complementary path, including the bridge anchor. */
            int tail = n - j - 1;
            memmove(s->points + i, s->points + j + 1, (size_t)tail * sizeof(DPoint));
            memmove(s->smooth + i, s->smooth + j + 1, (size_t)tail);
            s->count = i + tail;
        } else {
            s->count = j - i - 1;
            memmove(s->points, s->points + i + 1, (size_t)s->count * sizeof(DPoint));
            memmove(s->smooth, s->smooth + i + 1, (size_t)s->count);
        }
        s->twiceArcArea = 0;
        if (s->count < 3 || RollingOrientation(s) != sign) return 0;
    }
    return RoundedOutlineIsSimple(s);
}

/* Find a sampled fillet spanning from before tipA to after tipB.
   When tipA != tipB, all sharp corners in [tipA..tipB] share the same turn sign
   and the arc bridges across the narrow compound pocket between them. */
int BarFindClusterFillet(const LayoutOutline *s, int tipA, int tipB, double radius, double step,
                         FilletSupport *incoming, FilletSupport *outgoing,
                         SampledFillet *best, double *outStart, double *outEnd)
{
    int n = s->count;
    int clusterVerts = (tipB - tipA + n) % n;
    double turnA = FilletTurnAt(s, tipA);
    double sign = turnA > 0 ? 1.0 : -1.0;
    double signedRadius = sign * radius;
    double reach = tipA == tipB ? 3 * fmax(radius, radius * tan(fabs(turnA) / 2)) + step
                                : 6 * radius + step;
    int incomingCount = CollectFilletSupports(s, tipA, -1, signedRadius, reach, incoming);
    int outgoingCount = CollectFilletSupports(s, tipB, 1, signedRadius, reach, outgoing);
    double tolerance = step / 2;
    best->cost = HUGE_VAL;
    int i, j;
    for (i = 0; i < incomingCount && incoming[i].distanceFromTip <= best->cost + tolerance; i++) {
        FilletSupport a = incoming[i];
        for (j = 0; j < outgoingCount; j++) {
            FilletSupport b = outgoing[j];
            if (a.span + b.span + clusterVerts >= n ||
                a.distanceFromTip + b.distanceFromTip > best->cost + tolerance)
                break;

            double cross = OutlineCross(a.direction, b.direction);
            if (cross * sign <= 0 || fabs(cross) < 1e-8)
                continue;
            DPoint gap = OutlineSubtract(b.offsetOrigin, a.offsetOrigin);
            double alongIncoming = OutlineCross(gap, b.direction) / cross;
            double alongOutgoing = OutlineCross(gap, a.direction) / cross;
            if (alongIncoming < -tolerance || alongIncoming > a.length + tolerance ||
                alongOutgoing < -tolerance || alongOutgoing > b.length + tolerance)
                continue;

            double sweep = atan2(cross, OutlineDot(a.direction, b.direction));
            double chord = SampledArcStep(radius, step, sweep);
            int segments = OutlineArcSegments(radius, sweep, chord, 0);
            if (segments == 0 || fabs(sweep) / segments > 0.85 * ROUNDED_MAX_TURN)
                continue;

            double extension = fmax(0, fmax(-alongIncoming, alongIncoming - a.length)) +
                               fmax(0, fmax(-alongOutgoing, alongOutgoing - b.length));
            double cost = a.distanceFromTip + b.distanceFromTip +
                          a.length - alongIncoming + alongOutgoing + 4 * extension;
            if (cost >= best->cost)
                continue;

            best->incomingEdge = a.edge;
            best->outgoingEdge = b.edge;
            best->center = OutlinePoint(a.offsetOrigin.x + alongIncoming * a.direction.x,
                                        a.offsetOrigin.y + alongIncoming * a.direction.y);
            best->startAngle = atan2(-a.direction.x * signedRadius, a.direction.y * signedRadius);
            best->sweep = sweep;
            best->cost = cost;
        }
    }
    if (best->cost == HUGE_VAL) {
        for (i = 0; i < incomingCount; i++) for (j = 0; j < outgoingCount; j++) {
            FilletSupport a = incoming[i], b = outgoing[j];
            if (a.span + b.span + clusterVerts >= n) break;
            if (i) TryVertexFillet(s, a, b, 1, signedRadius, step, best);
            if (j) TryVertexFillet(s, a, b, 0, signedRadius, step, best);
        }
    }
    if (best->cost == HUGE_VAL) return 0;

    DPoint from = OutlineArcPoint(best->center, radius, best->startAngle);
    DPoint to = OutlineArcPoint(best->center, radius, best->startAngle + best->sweep);
    double sIdx = AHContactIndex(s, best->incomingEdge, from);
    double eIdx = AHContactIndex(s, best->outgoingEdge, to);
    int backEdges = (tipA - best->incomingEdge + n) % n;
    int fwdEdges = (best->outgoingEdge - tipB + n) % n;
    *outStart = (double)tipA - backEdges + (sIdx - best->incomingEdge);
    *outEnd = (double)tipA + clusterVerts + fwdEdges + (eIdx - best->outgoingEdge);
    return 1;
}

/* Verify that a candidate fillet arc's open polyline preserves required clearances
   to all inside and outside holes so tight corners downgrade individually. */
int BarArcClear(const SampledFillet *arc, double radius, double step,
                BarHole *holes, int count, BarRules *rules)
{
    if (!holes || count <= 0) return 1;
    LayoutOutline poly = {0};
    double chord = SampledArcStep(radius, step, arc->sweep);
    if (!OutlineAppendArc(&poly, arc->center, radius, arc->startAngle, arc->sweep, chord, 0, 1)) {
        FreeLayoutOutline(&poly);
        return 0;
    }
    int i, j, k, ok = 1;
    DPoint lo = poly.points[0], hi = poly.points[0];
    for (i = 0; i < poly.count; i++) {
        poly.points[i].x = round(poly.points[i].x);
        poly.points[i].y = round(poly.points[i].y);
        lo.x = fmin(lo.x, poly.points[i].x);
        lo.y = fmin(lo.y, poly.points[i].y);
        hi.x = fmax(hi.x, poly.points[i].x);
        hi.y = fmax(hi.y, poly.points[i].y);
    }
    for (k = 0; k < count && ok; k++) {
        BarHole *h = &holes[k];
        double d = h->inside ? rules->inner : rules->outer;
        if (lo.x > h->hi.x + d || h->lo.x > hi.x + d ||
            lo.y > h->hi.y + d || h->lo.y > hi.y + d) continue;
        LayoutOutline *hs = &h->shape;
        for (i = 0; i + 1 < poly.count && ok; i++) {
            DPoint p = poly.points[i], q = poly.points[i + 1];
            double left = fmin(p.x, q.x) - d, right = fmax(p.x, q.x) + d;
            double low = fmin(p.y, q.y) - d, high = fmax(p.y, q.y) + d;
            for (j = 0; j < hs->count; j++) {
                DPoint u = hs->points[j], v = hs->points[(j + 1) % hs->count];
                if ((u.x < left && v.x < left) || (u.x > right && v.x > right) ||
                    (u.y < low && v.y < low) || (u.y > high && v.y > high)) continue;
                if (FilletSegmentsIntersect(p, q, u, v) ||
                    OutlineDistance(p, RollingNearest(p, u, v)) < d ||
                    OutlineDistance(q, RollingNearest(q, u, v)) < d ||
                    OutlineDistance(u, RollingNearest(u, p, q)) < d ||
                    OutlineDistance(v, RollingNearest(v, p, q)) < d) {
                    ok = 0;
                    break;
                }
            }
        }
    }
    FreeLayoutOutline(&poly);
    return ok;
}

/* Cyclic 5-tier local fillet solver for P2 BAR boolean contours.
   Does not apply hexagon flat-protection heuristics, checks per-arc hole
   clearances, and bridges narrow consecutive same-sign sharp corner clusters. */
int BarLocalFilletsEx(LayoutOutline *raw, BarHole *holes, int count,
                      const double *radii, BarRules *rules, double minStep,
                      double minTurnRad, LayoutOutline *out)
{
    enum { BarMaxSpan = 4, BarMergePenalty = 100 };
    int n = raw->count, i, j, k, sp, m = 0, status = -1;
    double step = minStep + sqrt(2.0);
    LayoutOutline work = *raw;
    work.smooth = calloc(n, 1);
    int *tips = malloc(n * sizeof(*tips));
    if (!work.smooth || !tips) {
        free(work.smooth);
        free(tips);
        return -1;
    }
    for (i = 0; i < n; i++) {
        if (fabs(FilletTurnAt(&work, i)) >= minTurnRad) {
            work.smooth[i] = FILLET_SUPPORT_JOIN;
            tips[m++] = i;
        }
    }
    if (!m) {
        free(work.smooth);
        free(tips);
        return 2;
    }

    int maxSpan = m < BarMaxSpan ? m : BarMaxSpan;
    AHCandidate *cand = calloc((size_t)m * maxSpan * AHTierCount, sizeof(*cand));
    FilletSupport *supports = malloc(2 * (size_t)n * sizeof(*supports));
    int *dpCost = malloc((size_t)(m + 1) * AHTierCount * sizeof(int));
    int *dpPrevD = malloc((size_t)(m + 1) * AHTierCount * sizeof(int));
    int *dpPrevT = malloc((size_t)(m + 1) * AHTierCount * sizeof(int));
    int *dpSpan = malloc((size_t)(m + 1) * AHTierCount * sizeof(int));
    int *bestK = malloc((size_t)m * sizeof(int));
    int *bestSp = malloc((size_t)m * sizeof(int));
    int *bestT = malloc((size_t)m * sizeof(int));
    if (!cand || !supports || !dpCost || !dpPrevD || !dpPrevT || !dpSpan ||
        !bestK || !bestSp || !bestT)
        goto cleanup;

    for (k = 0; k < m; k++) {
        double sign0 = FilletTurnAt(&work, tips[k]) > 0 ? 1.0 : -1.0;
        double spanLen = 0;
        for (sp = 0; sp < maxSpan; sp++) {
            int kEnd = (k + sp) % m;
            if (sp > 0) {
                if ((FilletTurnAt(&work, tips[kEnd]) > 0 ? 1.0 : -1.0) != sign0)
                    break;
                int vPrev = tips[(k + sp - 1) % m], vCur = tips[kEnd];
                for (i = vPrev; i != vCur; i = (i + 1) % n)
                    spanLen += OutlineDistance(work.points[i], work.points[(i + 1) % n]);
                if (spanLen > 4 * radii[0])
                    break;
            }
            for (j = 0; j < AHTierCount; j++) {
                double r = radii[j];
                if (j && r == radii[j - 1]) continue;
                AHCandidate *c = &cand[(k * maxSpan + sp) * AHTierCount + j];
                if (!BarFindClusterFillet(&work, tips[k], tips[kEnd], r, step,
                                          supports, supports + n, &c->arc, &c->start, &c->end))
                    continue;
                if (!BarArcClear(&c->arc, r, step, holes, count, rules))
                    continue;
                c->from = OutlineArcPoint(c->arc.center, r, c->arc.startAngle);
                c->to = OutlineArcPoint(c->arc.center, r, c->arc.startAngle + c->arc.sweep);
                c->valid = 1;
            }
        }
    }

    int bestTotal = INT_MAX, bestCount = 0;
    int startLimit = m < maxSpan ? m : maxSpan;
    int startPos, firstSp, firstT;
    for (startPos = 0; startPos < startLimit; startPos++) {
        for (firstSp = 0; firstSp < maxSpan; firstSp++) {
            if (1 + firstSp > m) break;
            for (firstT = 0; firstT < AHTierCount; firstT++) {
                AHCandidate *firstC = &cand[(startPos * maxSpan + firstSp) * AHTierCount + firstT];
                if (!firstC->valid) continue;
                if (1 + firstSp == m) {
                    int cost = firstT + BarMergePenalty * firstSp;
                    if (cost < bestTotal && AHJoinFits(firstC, firstC, n, step)) {
                        bestTotal = cost;
                        bestCount = 1;
                        bestK[0] = startPos;
                        bestSp[0] = firstSp;
                        bestT[0] = firstT;
                    }
                    continue;
                }
                for (i = 0; i <= m; i++)
                    for (j = 0; j < AHTierCount; j++)
                        dpCost[i * AHTierCount + j] = INT_MAX;
                int d0 = 1 + firstSp;
                dpCost[d0 * AHTierCount + firstT] = firstT + BarMergePenalty * firstSp;
                dpPrevD[d0 * AHTierCount + firstT] = 0;
                dpPrevT[d0 * AHTierCount + firstT] = firstT;
                dpSpan[d0 * AHTierCount + firstT] = firstSp;

                int d, prevT;
                for (d = d0; d < m; d++) {
                    int kCur = (startPos + d) % m;
                    for (prevT = 0; prevT < AHTierCount; prevT++) {
                        int baseCost = dpCost[d * AHTierCount + prevT];
                        if (baseCost == INT_MAX || baseCost >= bestTotal) continue;
                        int pD = dpPrevD[d * AHTierCount + prevT];
                        int pSp = dpSpan[d * AHTierCount + prevT];
                        int kPrev = (startPos + pD) % m;
                        AHCandidate *prevC = &cand[(kPrev * maxSpan + pSp) * AHTierCount + prevT];
                        int wrap = kCur <= kPrev ? n : 0;
                        for (sp = 0; sp < maxSpan && d + 1 + sp <= m; sp++) {
                            int nextD = d + 1 + sp;
                            for (j = 0; j < AHTierCount; j++) {
                                AHCandidate *curC = &cand[(kCur * maxSpan + sp) * AHTierCount + j];
                                if (!curC->valid) continue;
                                int newCost = baseCost + j + BarMergePenalty * sp;
                                if (newCost >= dpCost[nextD * AHTierCount + j] || newCost >= bestTotal)
                                    continue;
                                if (!AHJoinFits(prevC, curC, wrap, step))
                                    continue;
                                dpCost[nextD * AHTierCount + j] = newCost;
                                dpPrevD[nextD * AHTierCount + j] = d;
                                dpPrevT[nextD * AHTierCount + j] = prevT;
                                dpSpan[nextD * AHTierCount + j] = sp;
                            }
                        }
                    }
                }
                for (j = 0; j < AHTierCount; j++) {
                    int total = dpCost[m * AHTierCount + j];
                    if (total >= bestTotal) continue;
                    int lastD = dpPrevD[m * AHTierCount + j];
                    int lastSp = dpSpan[m * AHTierCount + j];
                    int kLast = (startPos + lastD) % m;
                    AHCandidate *lastC = &cand[(kLast * maxSpan + lastSp) * AHTierCount + j];
                    int wrap = startPos <= kLast ? n : 0;
                    if (!AHJoinFits(lastC, firstC, wrap, step)) continue;
                    bestTotal = total;
                    int seqLen = 0, curD = m, curT = j;
                    while (curD > 0) {
                        int pD = dpPrevD[curD * AHTierCount + curT];
                        int pT = dpPrevT[curD * AHTierCount + curT];
                        int curSp = dpSpan[curD * AHTierCount + curT];
                        bestK[seqLen] = (startPos + pD) % m;
                        bestSp[seqLen] = curSp;
                        bestT[seqLen] = curT;
                        seqLen++;
                        curD = pD;
                        curT = pT;
                    }
                    for (i = 0; i < seqLen / 2; i++) {
                        int tmp;
                        tmp = bestK[i]; bestK[i] = bestK[seqLen - 1 - i]; bestK[seqLen - 1 - i] = tmp;
                        tmp = bestSp[i]; bestSp[i] = bestSp[seqLen - 1 - i]; bestSp[seqLen - 1 - i] = tmp;
                        tmp = bestT[i]; bestT[i] = bestT[seqLen - 1 - i]; bestT[seqLen - 1 - i] = tmp;
                    }
                    bestCount = seqLen;
                }
                if (!bestTotal) break;
            }
            if (!bestTotal) break;
        }
        if (!bestTotal) break;
    }

    status = 0;
    if (bestTotal == INT_MAX || !bestCount) goto cleanup;

    out->count = 0;
    out->twiceArcArea = 0;
    for (i = 0; i < bestCount; i++) {
        int nextI = (i + 1) % bestCount;
        AHCandidate *c = &cand[(bestK[i] * maxSpan + bestSp[i]) * AHTierCount + bestT[i]];
        AHCandidate *d = &cand[(bestK[nextI] * maxSpan + bestSp[nextI]) * AHTierCount + bestT[nextI]];
        SampledFillet arc = c->arc;
        double r = radii[bestT[i]], chord = SampledArcStep(r, step, arc.sweep);
        if (!OutlineAppendArc(out, arc.center, r, arc.startAngle, arc.sweep, chord, 0, 1)) {
            status = -1;
            goto cleanup;
        }
        DPoint start = d->from;
        int wrap = bestK[nextI] <= bestK[i] ? n : 0;
        double stop = d->start + wrap;
        for (j = (int)floor(c->end) + 1; j < stop; j++) {
            DPoint p = work.points[j % n];
            if (OutlineDistance(out->points[out->count - 1], p) < step || OutlineDistance(start, p) < step) continue;
            if (!OutlineAppend(out, p)) { status = -1; goto cleanup; }
        }
    }
    CloseLayoutOutline(out);
    out->twiceArcArea = 0;
    if (!ValidateRoundedOutline(out, minStep, 0) ||
        RollingOrientation(&work) != RollingOrientation(out) ||
        (holes && count > 0 && !BarCheck(out, holes, count, rules)))
        goto cleanup;
    for (i = 0; i < bestCount; i++) rules->fits[bestT[i]]++;
    status = 1;

cleanup:
    free(bestT);
    free(bestSp);
    free(bestK);
    free(dpSpan);
    free(dpPrevT);
    free(dpPrevD);
    free(dpCost);
    free(supports);
    free(cand);
    free(tips);
    free(work.smooth);
    return status;
}

int BarLocalFillets(LayoutOutline *raw, BarHole *holes, int count,
                    const double *radii, BarRules *rules, double minStep,
                    LayoutOutline *out)
{
    return BarLocalFilletsEx(raw, holes, count, radii, rules, minStep, M_PI / 18, out);
}

/* Round the P2 BAR contour using the same five radius tiers as Build_AH_Quarter:
   try clearance-aware local fillets (with narrow compound-corner bridging) first,
   then recover with full-contour filleting from max radius down to min radius. */
int BarFilletContour(LayoutOutline *raw, BarHole *holes, int count,
                     BarRules *rules, double minStep, LayoutOutline *rounded)
{
    double radii[AHTierCount];
    double step = minStep + sqrt(2.0);
    AHFilletRadii(rules->radius, rules->minRadius, radii);
    memset(rules->fits, 0, sizeof(rules->fits));
    rules->recovered = 0;

    int local = BarLocalFillets(raw, holes, count, radii, rules, minStep, rounded);
    if (local < 0) return 0;
    if (local == 1) return 1;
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
    if (!inside->n || !AHOperation(b,inside,LBoolOp_GROW,(long)rules->inner+12,NULL) ||
        !inside->n || !AHOperation(b,inside,LBoolOp_OR,0,NULL) || !inside->n) return 0;
    /* Close gaps between disconnected islands before cutting the outer
       clearance mask. BarCheck still validates the final rounded contour. */
    if (inside->n>1) {
        long r=(long)rules->radius;
        if (!AHOperation(b,inside,LBoolOp_GROW,r,NULL) || !inside->n ||
            !AHOperation(b,inside,LBoolOp_OR,0,NULL) || !inside->n ||
            !AHOperation(b,inside,LBoolOp_SHRINK,r,NULL) || !inside->n) return 0;
    }
    if (!outside->n) return 1;
    return AHOperation(b,outside,LBoolOp_GROW,(long)rules->outer+4,NULL) && outside->n &&
           AHOperation(b,inside,LBoolOp_SUBTRACT,0,outside) && inside->n;
}

/* Offset the original edges in memory. A UPI boolean per hole per probe
   would repeatedly export and re-import temporary GDS files. */
int BarShrink(LayoutOutline *src, BarHole *h, BarRules *rules)
{
    BarHole reduced={0};
    int n=src->count,i,j,ok=0;
    double sign=RollingOrientation(src),d=rules->shrink;
    DPoint *lines=malloc(3*n*sizeof(DPoint)),*dir,*corner;
    if (!lines) return -1;
    dir=lines+n;
    corner=dir+n;
    for (i=0;i<n;i++) {
        DPoint a=src->points[i],v=OutlineSubtract(src->points[(i+1)%n],a);
        double len=hypot(v.x,v.y);
        if (len<1e-8) goto done;
        dir[i]=OutlinePoint(v.x/len,v.y/len);
        lines[i]=OutlinePoint(a.x-sign*d*dir[i].y,a.y+sign*d*dir[i].x);
    }
    /* Short chords of a tessellated fillet can vanish during offsetting.
       Remove reversed segments and intersect their surviving neighbors. */
    while (n>=3) {
        for (i=0;i<n;i++) {
            j=(i+n-1)%n;
            double cross=OutlineCross(dir[j],dir[i]);
            DPoint delta=OutlineSubtract(lines[i],lines[j]);
            if (fabs(cross)<1e-10) {
                if (OutlineDot(dir[j],dir[i])<0 || fabs(OutlineCross(delta,dir[i]))>0.01) goto done;
                corner[i]=lines[i];
            } else {
                double t=OutlineCross(delta,dir[i])/cross;
                corner[i]=OutlinePoint(lines[j].x+t*dir[j].x,lines[j].y+t*dir[j].y);
            }
        }
        for (i=0;i<n;i++)
            if (OutlineDot(OutlineSubtract(corner[(i+1)%n],corner[i]),dir[i])<=0) break;
        if (i==n) break;
        n--;
        memmove(lines+i,lines+i+1,(n-i)*sizeof(DPoint));
        memmove(dir+i,dir+i+1,(n-i)*sizeof(DPoint));
    }
    if (n<3) goto done;
    for (i=0;i<n;i++) {
        DPoint v=OutlinePoint(round(corner[i].x),round(corner[i].y));
        if (!isfinite(v.x) || !isfinite(v.y) || fabs(v.x)>WORLD_MAX || fabs(v.y)>WORLD_MAX) goto done;
        if (!OutlineAppend(&reduced.shape,v)) { ok=-1; goto done; }
    }
    if (!BarMeasure(&reduced) || RollingOrientation(&reduced.shape)!=sign ||
        !RoundedOutlineIsSimple(&reduced.shape) || !BarContains(src,&reduced) ||
        !BarEdgeGap(src,&reduced.shape,d-0.71)) goto done;
    FreeLayoutOutline(&h->shape);
    *h=reduced;
    h->inside=h->changed=1;
    ok=1;
done:
    free(lines);
    if (ok!=1) FreeLayoutOutline(&reduced.shape);
    return ok;
}

/* Evenly redistribute inside holes via constraint-preserving Laplacian
   relaxation on the original inside-neighbor graph so 2, 3, or N rows stay
   uniformly spaced while strictly preserving BarNeighbors and guide containment. */
void BarRelaxHoles(LayoutOutline *guide, BarHole *holes, const DPoint *origCenters,
                   int n, BarRules *rules)
{
    if (rules->shrink < 1) return;
    double minPitch = HUGE_VAL;
    int i, j, k, iter;
    for (i = 0; i < n; i++) if (holes[i].inside) {
        double best = HUGE_VAL;
        for (j = 0; j < n; j++) if (j != i && holes[j].inside) {
            double d = OutlineDistance(origCenters[i], origCenters[j]);
            if (d < best) best = d;
        }
        if (best < minPitch && best > 1) minPitch = best;
    }
    if (!isfinite(minPitch)) return;
    double neighborCut = 1.35 * minPitch;

    BarHole test = {0};
    for (iter = 0; iter < 32; iter++) {
        int anyMoved = 0;
        for (i = 0; i < n; i++) {
            if (!holes[i].inside) continue;
            double sx = 0, sy = 0;
            int deg = 0;
            for (j = 0; j < n; j++) {
                if (j == i || !holes[j].inside) continue;
                if (OutlineDistance(origCenters[i], origCenters[j]) <= neighborCut) {
                    sx += holes[j].center.x + (origCenters[i].x - origCenters[j].x);
                    sy += holes[j].center.y + (origCenters[i].y - origCenters[j].y);
                    deg++;
                }
            }
            if (!deg) continue;
            double tx = sx / deg, ty = sy / deg;
            double ux = tx - origCenters[i].x, uy = ty - origCenters[i].y;
            double ulen = hypot(ux, uy);
            if (ulen > rules->shrink) {
                tx = origCenters[i].x + ux * (rules->shrink / ulen);
                ty = origCenters[i].y + uy * (rules->shrink / ulen);
            }
            double stepX = tx - holes[i].center.x, stepY = ty - holes[i].center.y;
            double stepLen = hypot(stepX, stepY);
            if (stepLen < (holes[i].changed ? 2.0 : 20.0)) continue;

            double frac;
            for (frac = 1.0; frac >= 0.125; frac *= 0.5) {
                double dx = round(stepX * frac), dy = round(stepY * frac);
                if (!dx && !dy) continue;
                if (AHClearance(guide, holes[i].center.x + dx, holes[i].center.y + dy) < 0)
                    continue;
                test.shape.count = 0;
                int ok = 1;
                for (k = 0; k < holes[i].shape.count; k++) {
                    DPoint v = holes[i].shape.points[k];
                    if (!OutlineAppend(&test.shape, OutlinePoint(v.x + dx, v.y + dy))) { ok = 0; break; }
                }
                if (!ok || !BarMeasure(&test)) continue;
                if (!BarNeighbors(&test, holes, n, i, rules)) continue;
                int wasChanged = holes[i].changed;
                FreeLayoutOutline(&holes[i].shape);
                holes[i] = test;
                holes[i].inside = 1;
                holes[i].changed = 1;
                if (!wasChanged)
                    rules->moved++;
                memset(&test, 0, sizeof(test));
                anyMoved = 1;
                break;
            }
        }
        if (!anyMoved) break;
    }
    FreeLayoutOutline(&test.shape);
}

/* Borrow fixed contours and retain the best successful placement separately. */
int BarAutoFit(LayoutOutline *guide, BarHole *holes, int n, BarRules *rules, int *problem)
{
    int i,needed=0,found=0;
    long low=1,high=(long)fmax(rules->gap,rules->inner+rules->outer+16);
    BarHole *trial,*best;
    DPoint *origCenters;
    rules->shrink=0;
    for (i=0;i<n;i++) {
        holes[i].changed=BarNeedsAdjustment(holes,n,i,rules);
        if (holes[i].changed) {
            *problem=i;
            needed++;
        }
    }
    if (!needed) return 1;
    trial=calloc(n,2*sizeof(*trial));
    origCenters=malloc((size_t)n*sizeof(*origCenters));
    if (!trial || !origCenters) { free(trial); free(origCenters); return -1; }
    for (i=0;i<n;i++) origCenters[i]=holes[i].center;
    best=trial+n;
    for (i=0;i<n;i++) if (!holes[i].changed) trial[i]=holes[i];
    while (low<=high) {
        long amount=low+(high-low)/2;
        BarRules candidate=*rules;
        int status=1;
        candidate.shrink=amount;
        candidate.moved=candidate.relaxed=0;
        for (i=0;i<n;i++) if (holes[i].changed) {
            status=BarShrink(&holes[i].shape,&trial[i],&candidate);
            if (status<=0) { *problem=i; break; }
        }
        if (status<0) { found=-1; break; }
        if (!status) {
            /* A collapsed or split hole limits the common offset. */
            high=amount-1;
            continue;
        }
        for (i=0;i<n;i++) if (holes[i].changed) {
            status=BarAdjust(guide,trial,n,i,&candidate);
            if (status<=0) { *problem=i; break; }
        }
        if (status<0) { found=-1; break; }
        if (!status) {
            low=amount+1;
            continue;
        }
        for (i=0;i<n;i++) if (holes[i].changed) {
            FreeLayoutOutline(&best[i].shape);
            best[i]=trial[i];
            memset(&trial[i],0,sizeof(trial[i]));
        }
        *rules=candidate;
        found=1;
        high=amount-1;
    }
    for (i=0;i<n;i++) if (holes[i].changed) {
        FreeLayoutOutline(&trial[i].shape);
        if (found==1) {
            FreeLayoutOutline(&holes[i].shape);
            holes[i]=best[i];
        } else FreeLayoutOutline(&best[i].shape);
    }
    if (found==1) BarRelaxHoles(guide,holes,origCenters,n,rules);
    free(origCenters);
    free(trial);
    return found;
}

#include "Ledit_P2Join.h"

/* A placement contributes its full AH set only when at least one of its
   own transformed centroids is selected. Keep all other holes as obstacles. */
int BarPartition(AHSet *raw, AHSet *ends, LayoutOutline *guide, AHSet *selected, AHSet *fixed)
{
    int first=0,i,j;
    for (i=0;i<ends->n;i++) {
        int hit=0;
        for (j=first;j<raw->n;j++) {
            if (!hit) {
                BarHole h={0};
                int ok=ReadLayoutOutline(raw->v[j],&h.shape,0,0.5,0) && BarMeasure(&h);
                FreeLayoutOutline(&h.shape);
                if (!ok) return 0;
                hit=AHClearance(guide,h.center.x,h.center.y)>=0;
            }
            if (raw->v[j]==ends->v[i]) break;
        }
        if (j==raw->n) return 0;
        for (;first<=j;first++)
            if (!AHAdd(hit ? selected : fixed,raw->v[first])) return 0;
    }
    return first==raw->n;
}

int BarReadHoles(AHBuild *b,LCell source,LayoutOutline *guide,AHSet *all,int *outputCount)
{
    LTransform_Ex99 path[32];
    AHSet raw={0},ends={0},fixed={0};
    int i,ok=0;
    if (!AHCollectGroups(b,source,b->ah,&raw,path,0,&ends) ||
        !BarPartition(&raw,&ends,guide,all,&fixed)) goto done;
    if (!all->n) { ok=1; goto done; }
    if (!AHOperation(b,all,LBoolOp_OR,0,NULL) || !all->n) goto done;
    *outputCount=all->n;
    for (i=0;i<fixed.n;i++) if (!AHAdd(all,fixed.v[i])) goto done;
    ok=1;
done:
    free(raw.v);
    free(ends.v);
    free(fixed.v);
    return ok;
}

/* This independent export is intentionally not instanced in Result. */
int BarCopyHole(LCell full,LLayer layer,LObject obj,int changed,int run,LCell *modified)
{
    if (!obj || !LObject_Copy(full,layer,obj)) return 0;
    if (!changed) return 1;
    if (!*modified) {
        char label[64];
        snprintf(label,sizeof(label),"XBAR%d_AH_Modified",run);
        *modified=LCell_New(LCell_GetFile(full),label);
    }
    return *modified && LObject_Copy(*modified,layer,obj);
}

int BarRun(AHBuild *b, LCell source, LObject frame, LayoutOutline *guide,
           BarRules *rules, int run, LCell *modified, char *error)
{
    AHSet all={0},bar={0},outside={0};
    BarHole *holes=NULL;
    LayoutOutline raw={0},rounded={0};
    LCell work=b->cells[AHWork];
    int i,n=0,ok=0;
    strcpy(error,"Cannot read polygons on 50/0 in this cell hierarchy.");
    b->ignoredGuide=frame;
    int outputCount=0;
    if (!BarReadHoles(b,source,guide,&all,&outputCount)) goto done;
    if (!outputCount) {
        strcpy(error,"No 50/0 area centroids inside the selected polygon.");
        goto done;
    }
    n=all.n;
    holes=calloc(n,sizeof(*holes));
    if (!holes) goto done;
    for (i=0;i<n;i++) {
        BarHole *h=&holes[i];
        if (!ReadLayoutOutline(all.v[i],&h->shape,0,0.5,0) || !BarMeasure(h)) goto done;
        h->inside=i<outputCount && AHClearance(guide,h->center.x,h->center.y)>=0;
        rules->inside+=h->inside;
    }
    if (!rules->inside) {
        strcpy(error,"No 50/0 area centroids inside the selected polygon.");
        goto done;
    }
    int problem=0;
    int placed=BarAutoFit(guide,holes,n,rules,&problem);
    if (placed<=0) {
        double unit=LFile_IntUtoMicrons(LCell_GetFile(source),1);
        snprintf(error,300,"%s near (%.3f, %.3f) um.",
                 placed<0 ? "AH shrink operation failed" : "No common AH shrink found for the specified clearances",
                 holes[problem].center.x*unit,holes[problem].center.y*unit);
        goto done;
    }
    strcpy(error,"Unable to write AH.");
    BarHole bounds={0};
    for (i=0;i<outputCount;i++) {
        BarHole *h=&holes[i];
        LObject obj=all.v[i];
        if (h->changed) obj=WriteRoundedOutline(work,b->guide,&h->shape);
        if (!BarCopyHole(b->cells[AHInside],b->ah,obj,h->changed,run,modified)) goto done;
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
        if (!holes[i].inside && !BarApart(&holes[i],&bounds,rules->inner+rules->outer+16) &&
            !AHAdd(&outside,all.v[i])) goto done;
    if (!BarMasks(b,&bar,&outside,rules)) goto done;

    double step=RoundedMinimumPointSpacing(LCell_GetFile(source));
    int hasContour=AHContour(&bar,&raw);
    int voidsOk=hasContour && BarFillVoids(&raw);
    int fit=voidsOk && BarFilletContour(&raw,holes,n,rules,step,&rounded);
    if (!fit) {
        const char *tmpDir=getenv("TEMP");
        if (tmpDir && *tmpDir) {
            char dpath[512];
            snprintf(dpath,sizeof(dpath),"%s\\p2bar_fail_diag.txt",tmpDir);
            FILE *df=fopen(dpath,"w");
            if (df) {
                int z,k;
                BarHole gbox={0}; gbox.shape=*guide; BarMeasure(&gbox);
                fprintf(df,"stage bar_n=%d hasContour=%d voidsOk=%d raw_count=%d rounded_count=%d\n",
                        bar.n,hasContour,voidsOk,raw.count,rounded.count);
                fprintf(df,"rules gap=%.0f inner=%.0f outer=%.0f radius=%.0f minRadius=%.0f shrink=%.0f step=%.2f inside=%d moved=%d relaxed=%d\n",
                        rules->gap,rules->inner,rules->outer,rules->radius,rules->minRadius,rules->shrink,step,
                        rules->inside,rules->moved,rules->relaxed);
                fprintf(df,"-2 0 %d\n",guide->count);
                for (k=0;k<guide->count;k++) fprintf(df,"%.0f %.0f\n",guide->points[k].x,guide->points[k].y);
                fprintf(df,"-1 0 %d\n",raw.count);
                for (k=0;k<raw.count;k++) fprintf(df,"%.0f %.0f\n",raw.points[k].x,raw.points[k].y);
                for (z=0;z<n;z++) {
                    if (BarApart(&gbox,&holes[z],30000)) continue;
                    LayoutOutline *ss=&holes[z].shape;
                    fprintf(df,"%d %d %d\n",z,holes[z].inside,ss->count);
                    for (k=0;k<ss->count;k++) fprintf(df,"%.0f %.0f\n",ss->points[k].x,ss->points[k].y);
                }
                fclose(df);
            }
        }
        snprintf(rules->join,sizeof(rules->join),"Stage: bar.n=%d contour=%d voids=%d raw=%d",
                 bar.n,hasContour,voidsOk,raw.count);
    }
    strcpy(error,"Could not create P2 BAR or its assembly.");
    if (fit) {
        if (!WriteRoundedOutline(b->cells[AHP2],b->p2,&rounded)) goto done;
        if (!JoinAutomatic(b,source,&rounded,holes,n,rules,run)) goto done;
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
    if (!selection) { JoinP2Bar(source); return; }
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
                          {"Minimum corner radius (um)","1.85"}};
    if (!LDialog_MultiLineInputBox("Experimental P2 BAR",fields,5)) return;
    LCoord d[5];
    int i;
    for (i=0;i<5;i++) if (!ReadLayoutDistance(file,fields[i].value,&d[i]) || d[i]<1) break;
    if (i<5 || d[4]>d[3]) {
        LDialog_AlertBox("Use positive distances and a minimum corner radius no larger than the corner radius.");
        return;
    }
    BarRules rules={0};
    rules.gap=d[0];
    rules.inner=d[1];
    rules.outer=d[2];
    rules.radius=d[3];
    rules.minRadius=d[4];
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
    const char *names[]={"AH","P2","Result","Scratch","Review","Join","AH_Modified"};
    char name[64],error[320]="Cannot create P2 BAR cells.",message[480];
    LCell modified=NULL;
    int run,ok=0;
    for (run=1;run<=9999;run++) {
        for (i=0;i<7;i++) {
            snprintf(name,sizeof(name),"XBAR%d_%s",run,names[i]);
            if (LCell_Find(file,name)) break;
        }
        if (i==7) break;
    }
    if (run<=9999) {
        for (i=0;i<4;i++) {
            snprintf(name,sizeof(name),"XBAR%d_%s",run,names[i]);
            b.cells[slots[i]]=LCell_New(file,name);
            if (!b.cells[slots[i]]) break;
        }
        if (i==4) ok=BarRun(&b,source,frame,&guide,&rules,run,&modified,error);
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
    if (!ok && b.cells[AHReview] && LCell_Delete(b.cells[AHReview])!=LStatusOK) failed++;
    if (!ok && modified && LCell_Delete(modified)!=LStatusOK) failed++;
    double shrinkUm=LFile_IntUtoMicrons(file,(long)rules.shrink);
    if (ok==1) snprintf(message,sizeof(message),
        "XBAR%d_Result: %d inside, %d adjusted, common shrink %.4f um, %d needed extra room.\nRounded BAR passed spacing checks.\n%s\n"
        "Fits by radius (max to min): %d / %d / %d / %d / %d. Recovered: %d. Cleanup failures: %d.",
        run,rules.inside,rules.moved,shrinkUm,rules.relaxed,rules.join,
        rules.fits[0],rules.fits[1],rules.fits[2],rules.fits[3],rules.fits[4],rules.recovered,failed);
    else if (ok==2) snprintf(message,sizeof(message),
        "XBAR%d_Review: %d inside, %d adjusted, common shrink %.4f um, %d needed extra room.\n"
        "REVIEW ONLY: unrounded P2 saved (%s). Check connectivity, radius and spacing.\nCleanup failures: %d.",
        run,rules.inside,rules.moved,shrinkUm,rules.relaxed,rules.join,failed);
    else snprintf(message,sizeof(message),"%s Cleanup failures: %d.",error,failed);
    if (ok && modified) {
        int used=(int)strlen(message);
        snprintf(message+used,sizeof(message)-used,"\nChanged holes only: XBAR%d_AH_Modified",run);
    }
    LDialog_AlertBox(message);
}

/* Supplementary standalone macro: round sharp outer corners of manually
   repaired P2 BAR polygons using the same 5-tier local fillet solver while
   leaving smooth grown outer arcs untouched. Optionally strips residual voids. */
void RoundP2BarCorners(void)
{
    LCell cell = LCell_GetVisible();
    LSelection selection = LSelection_GetList();
    if (!cell || !selection) {
        LDialog_AlertBox("Select one or more P2 BAR polygons to round.");
        return;
    }
    int polyCount = 0;
    LSelection item;
    for (item = selection; item; item = LSelection_GetNext(item)) {
        LObject obj = LSelection_GetObject(item);
        if (obj && LObject_GetShape(obj) == LPolygon) polyCount++;
    }
    if (!polyCount) {
        LDialog_AlertBox("Select one or more polygons in the current cell.");
        return;
    }

    LDialogItem fields[] = {
        {"Corner radius (um)", "4"},
        {"Minimum corner radius (um)", "1.85"},
        {"Sharp corner threshold (deg)", "10"},
        {"Auto-fill internal voids (1=yes, 0=no)", "1"}
    };
    if (!LDialog_MultiLineInputBox("Round P2 BAR outer corners (5 tiers)", fields, 4))
        return;

    LFile file = LCell_GetFile(cell);
    LCoord radius, minRadius;
    char *end;
    double thresholdDeg = strtod(fields[2].value, &end);
    int fillVoids = strcmp(fields[3].value, "1") == 0;
    if (!ReadLayoutDistance(file, fields[0].value, &radius) || radius < 1 ||
        !ReadLayoutDistance(file, fields[1].value, &minRadius) || minRadius < 1 ||
        minRadius > radius || end == fields[2].value || *end ||
        !isfinite(thresholdDeg) || thresholdDeg <= 0 || thresholdDeg >= 180 ||
        (!fillVoids && strcmp(fields[3].value, "0") != 0)) {
        LDialog_AlertBox("Enter 0 < min radius <= radius, threshold in (0, 180) deg, and 0 or 1 for void filling.");
        return;
    }

    OutputLayerChoice output;
    if (!ChooseOutputLayer(cell, 1, &output))
        return;

    LObject *sources = malloc((size_t)polyCount * sizeof(*sources));
    LObject *created = malloc((size_t)polyCount * sizeof(*created));
    if (!sources || !created) {
        free(sources);
        free(created);
        LDialog_AlertBox("Could not allocate selection list.");
        return;
    }
    int idx = 0;
    for (item = selection; item; item = LSelection_GetNext(item)) {
        LObject obj = LSelection_GetObject(item);
        if (obj && LObject_GetShape(obj) == LPolygon) sources[idx++] = obj;
    }

    double minStep = RoundedMinimumPointSpacing(file);
    double step = minStep + sqrt(2.0);
    double thresholdRad = thresholdDeg * M_PI / 180.0;
    double radii[AHTierCount];
    AHFilletRadii((double)radius, (double)minRadius, radii);

    int doneCount = 0, skipped = 0, unchanged = 0, recovered = 0;
    int totalFits[AHTierCount] = {0};
    int i, j;
    for (i = 0; i < polyCount; i++) {
        LLayer layer = ResolveObjectOutputLayer(cell, &output, sources[i]);
        if (!layer) continue;

        LayoutOutline raw = {0}, rounded = {0};
        BarRules rules = {0};
        rules.radius = (double)radius;
        rules.minRadius = (double)minRadius;

        int ok = ReadLayoutOutline(sources[i], &raw, 0, 0.5, 0);
        CloseLayoutOutline(&raw);
        if (ok && raw.count >= 3 && OutlineArea(&raw) > 0) {
            ok = fillVoids ? BarFillVoids(&raw) : RoundedOutlineIsSimple(&raw);
        } else {
            ok = 0;
        }

        int status = 0;
        if (ok) {
            status = BarLocalFilletsEx(&raw, NULL, 0, radii, &rules, minStep, thresholdRad, &rounded);
            if (status == 0) {
                /* Fallback to full-contour 5-tier filleting when local splice fails. */
                int tier, corners = 0;
                for (j = 0; j < raw.count; j++)
                    if (fabs(FilletTurnAt(&raw, j)) >= thresholdRad) corners++;
                for (tier = 0; tier < AHTierCount; tier++) {
                    double r = radii[tier], applied = 0;
                    if (tier && r == radii[tier - 1]) continue;
                    rounded.count = 0;
                    rounded.twiceArcArea = 0;
                    if (RoundFilletContour(&raw, &rounded, r, minStep, step, &applied) &&
                        ValidateRoundedOutline(&rounded, minStep, 0) &&
                        RollingOrientation(&raw) == RollingOrientation(&rounded) &&
                        RollingFit(&rounded, r, step)) {
                        rules.fits[tier] += corners ? corners : 1;
                        recovered++;
                        status = 1;
                        break;
                    }
                }
            }
        }

        if (status == 1) {
            LObject outObj = WriteRoundedOutline(cell, layer, &rounded);
            if (outObj) {
                created[doneCount++] = outObj;
                for (j = 0; j < AHTierCount; j++) totalFits[j] += rules.fits[j];
            } else {
                skipped++;
            }
        } else if (status == 2) {
            unchanged++;
        } else {
            skipped++;
        }

        FreeLayoutOutline(&raw);
        FreeLayoutOutline(&rounded);
    }

    if (doneCount > 0) {
        LSelection_DeselectAll();
        for (i = 0; i < doneCount; i++) LSelection_AddObject(created[i]);
    }
    free(sources);
    free(created);
    LDisplay_Refresh();
    ReportSkippedOutputLayers(&output);

    char msg[360];
    snprintf(msg, sizeof(msg),
             "Rounded %d P2 BAR polygon(s). Skipped: %d. No sharp corners: %d.\n"
             "Fits by radius (max to min): %d / %d / %d / %d / %d. Recovered: %d.",
             doneCount, skipped, unchanged,
             totalFits[0], totalFits[1], totalFits[2], totalFits[3], totalFits[4], recovered);
    LDialog_AlertBox(msg);
}
#endif
