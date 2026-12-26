/* Snap selected small shapes onto the outer boundary of the largest selected
   shape, with a signed offset (+out / -in) and optional uniform distribution
   between the two fixed end shapes. */
#ifndef LEDIT_BOUNDARY_SNAP_H
#define LEDIT_BOUNDARY_SNAP_H

typedef struct {
    DPoint lo, hi;
} SnapEdgeBox;

typedef struct {
    int isCorner;
    DPoint a, b, n;
    double ang0, sweep;
    double s0, len;
} SnapSpan;

typedef struct {
    int isCircle;
    DPoint center;
    double radius;
    SnapSpan *spans;
    int count;
    double totalLen;
} SnapLoop;

typedef struct {
#ifndef LEDIT_BOUNDARY_SNAP_GEOM_ONLY
    LObject object;
#endif
    LayoutOutline shape;
    SnapEdgeBox *edges;
    DPoint center, lo, hi;
    double area, radius;
    int isCircle;
    DPoint targetCenter;
} SnapItem;

static void SnapFreeItem(SnapItem *item)
{
    FreeLayoutOutline(&item->shape);
    free(item->edges);
    item->edges = NULL;
}

static void SnapFreeLoop(SnapLoop *loop)
{
    free(loop->spans);
    loop->spans = NULL;
    loop->count = 0;
}

static double SnapSignedArea(const LayoutOutline *s)
{
    double area = 0;
    int i;
    for (i = 0; i < s->count; i++)
        area += OutlineCross(s->points[i], s->points[(i + 1) % s->count]);
    return area * 0.5;
}

static int SnapPrepareOutline(SnapItem *item)
{
    LayoutOutline *s = &item->shape;
    CloseLayoutOutline(s);
    int i, out = 0;
    for (i = 0; i < s->count; i++)
    {
        if (out == 0 || OutlineDistance(s->points[out - 1], s->points[i]) > 1e-7)
            s->points[out++] = s->points[i];
    }
    while (out > 1 && OutlineDistance(s->points[0], s->points[out - 1]) <= 1e-7)
        out--;
    s->count = out;
    if (s->count < 3)
        return 0;

    double signedArea = SnapSignedArea(s);
    if (fabs(signedArea) < 1e-4)
        return 0;
    if (signedArea < 0)
    {
        for (i = 0; i < s->count / 2; i++)
        {
            DPoint tmp = s->points[i];
            s->points[i] = s->points[s->count - 1 - i];
            s->points[s->count - 1 - i] = tmp;
        }
        signedArea = -signedArea;
    }

    DPoint base = s->points[0];
    item->lo = item->hi = base;
    double cx = 0, cy = 0, twice = 0;
    for (i = 1; i < s->count; i++)
    {
        DPoint p = s->points[i];
        item->lo.x = fmin(item->lo.x, p.x);
        item->lo.y = fmin(item->lo.y, p.y);
        item->hi.x = fmax(item->hi.x, p.x);
        item->hi.y = fmax(item->hi.y, p.y);
        DPoint a = OutlineSubtract(s->points[i - 1], base);
        DPoint b = OutlineSubtract(p, base);
        double cross = OutlineCross(a, b);
        twice += cross;
        cx += cross * (a.x + b.x);
        cy += cross * (a.y + b.y);
    }
    if (!item->isCircle)
    {
        item->area = fabs(twice) * 0.5;
        if (item->area < 1e-4)
            return 0;
        item->center = OutlinePoint(base.x + cx / (3.0 * twice),
                                    base.y + cy / (3.0 * twice));
        double maxR = 0;
        for (i = 0; i < s->count; i++)
            maxR = fmax(maxR, OutlineDistance(item->center, s->points[i]));
        item->radius = maxR;
    }
    else
    {
        item->lo = OutlinePoint(item->center.x - item->radius, item->center.y - item->radius);
        item->hi = OutlinePoint(item->center.x + item->radius, item->center.y + item->radius);
        item->area = M_PI * item->radius * item->radius;
    }
    item->targetCenter = item->center;
    return 1;
}

static int SnapBuildEdgeBoxes(SnapItem *item)
{
    if (item->isCircle)
        return 1;
    int n = item->shape.count, i;
    item->edges = (SnapEdgeBox *)malloc((size_t)n * sizeof(*item->edges));
    if (!item->edges)
        return 0;
    for (i = 0; i < n; i++)
    {
        DPoint a = item->shape.points[i];
        DPoint b = item->shape.points[(i + 1) % n];
        item->edges[i].lo = OutlinePoint(fmin(a.x, b.x), fmin(a.y, b.y));
        item->edges[i].hi = OutlinePoint(fmax(a.x, b.x), fmax(a.y, b.y));
    }
    return 1;
}

static int SnapPointInside(const LayoutOutline *s, DPoint p)
{
    int i, j, inside = 0;
    for (i = 0, j = s->count - 1; i < s->count; j = i++)
    {
        DPoint a = s->points[j], b = s->points[i];
        if ((a.y > p.y) != (b.y > p.y) &&
            p.x < a.x + (p.y - a.y) * (b.x - a.x) / (b.y - a.y))
            inside = !inside;
    }
    return inside;
}

static double SnapSegSegDist(DPoint a, DPoint b, DPoint c, DPoint d)
{
    if (FilletSegmentsIntersect(a, b, c, d))
        return 0.0;
    double d1 = OutlineDistance(a, RollingNearest(a, c, d));
    double d2 = OutlineDistance(b, RollingNearest(b, c, d));
    double d3 = OutlineDistance(c, RollingNearest(c, a, b));
    double d4 = OutlineDistance(d, RollingNearest(d, a, b));
    return fmin(fmin(d1, d2), fmin(d3, d4));
}

static double SnapSupportRadius(const SnapItem *s, DPoint dir)
{
    if (s->isCircle)
        return s->radius;
    double best = 0;
    int i;
    for (i = 0; i < s->shape.count; i++)
    {
        double proj = OutlineDot(OutlineSubtract(s->shape.points[i], s->center), dir);
        if (proj > best)
            best = proj;
    }
    return best;
}

/* Signed edge-to-edge gap between two shapes placed at centers cA and cB.
   Positive when disjoint, negative when overlapping. */
static double SnapPairSignedGap(const SnapItem *a, DPoint cA, const SnapItem *b, DPoint cB)
{
    if (a->isCircle && b->isCircle)
        return OutlineDistance(cA, cB) - a->radius - b->radius;

    if (a->isCircle && !b->isCircle)
    {
        DPoint shift = OutlineSubtract(cB, b->center);
        DPoint local = OutlineSubtract(cA, shift);
        return -AHClearance(&b->shape, local.x, local.y) - a->radius;
    }
    if (!a->isCircle && b->isCircle)
    {
        DPoint shift = OutlineSubtract(cA, a->center);
        DPoint local = OutlineSubtract(cB, shift);
        return -AHClearance(&a->shape, local.x, local.y) - b->radius;
    }

    DPoint dA = OutlineSubtract(cA, a->center);
    DPoint dB = OutlineSubtract(cB, b->center);
    int overlap = 0;
    double minDist = HUGE_VAL;

    DPoint aLo = OutlinePoint(a->lo.x + dA.x, a->lo.y + dA.y);
    DPoint aHi = OutlinePoint(a->hi.x + dA.x, a->hi.y + dA.y);
    DPoint bLo = OutlinePoint(b->lo.x + dB.x, b->lo.y + dB.y);
    DPoint bHi = OutlinePoint(b->hi.x + dB.x, b->hi.y + dB.y);

    if (aLo.x <= bHi.x && bLo.x <= aHi.x && aLo.y <= bHi.y && bLo.y <= aHi.y)
    {
        DPoint pA0 = OutlinePoint(a->shape.points[0].x + dA.x - dB.x,
                                  a->shape.points[0].y + dA.y - dB.y);
        DPoint pB0 = OutlinePoint(b->shape.points[0].x + dB.x - dA.x,
                                  b->shape.points[0].y + dB.y - dA.y);
        if (SnapPointInside(&b->shape, pA0) || SnapPointInside(&a->shape, pB0))
            overlap = 1;
    }

    if (!overlap)
    {
        int i, j, na = a->shape.count, nb = b->shape.count;
        for (i = 0; i < na && !overlap; i++)
        {
            DPoint p = OutlinePoint(a->shape.points[i].x + dA.x, a->shape.points[i].y + dA.y);
            DPoint q = OutlinePoint(a->shape.points[(i + 1) % na].x + dA.x, a->shape.points[(i + 1) % na].y + dA.y);
            double px0 = fmin(p.x, q.x), px1 = fmax(p.x, q.x);
            double py0 = fmin(p.y, q.y), py1 = fmax(p.y, q.y);
            for (j = 0; j < nb; j++)
            {
                DPoint u = OutlinePoint(b->shape.points[j].x + dB.x, b->shape.points[j].y + dB.y);
                DPoint v = OutlinePoint(b->shape.points[(j + 1) % nb].x + dB.x, b->shape.points[(j + 1) % nb].y + dB.y);
                if (minDist < HUGE_VAL)
                {
                    if (fmax(u.x, v.x) < px0 - minDist || fmin(u.x, v.x) > px1 + minDist ||
                        fmax(u.y, v.y) < py0 - minDist || fmin(u.y, v.y) > py1 + minDist)
                        continue;
                }
                double dist = SnapSegSegDist(p, q, u, v);
                if (dist == 0.0)
                {
                    overlap = 1;
                    break;
                }
                if (dist < minDist)
                    minDist = dist;
            }
        }
    }

    if (!overlap)
        return minDist;

    DPoint delta = OutlineSubtract(cB, cA);
    double centerDist = hypot(delta.x, delta.y);
    if (centerDist < 1e-9)
        return -(a->radius + b->radius);
    DPoint dir = OutlinePoint(delta.x / centerDist, delta.y / centerDist);
    DPoint neg = OutlinePoint(-dir.x, -dir.y);
    double rA = SnapSupportRadius(a, dir);
    double rB = SnapSupportRadius(b, neg);
    return fmin(-1e-6, centerDist - rA - rB);
}

/* Return 1 iff item S centered at c lies completely outside target T
   with edge-to-edge clearance at least req (>= 0). */
static int SnapItemClearOfTarget(const SnapItem *target, const SnapItem *s, DPoint c, double req)
{
    if (req < 0)
        req = 0;

    if (target->isCircle && s->isCircle)
        return OutlineDistance(c, target->center) >= target->radius + s->radius + req - 1e-7;

    if (target->isCircle && !s->isCircle)
    {
        DPoint shift = OutlineSubtract(c, s->center);
        DPoint tc = OutlineSubtract(target->center, shift);
        if (SnapPointInside(&s->shape, tc))
            return 0;
        double limit = target->radius + req - 1e-7;
        int i, n = s->shape.count;
        for (i = 0; i < n; i++)
        {
            DPoint a = s->shape.points[i], b = s->shape.points[(i + 1) % n];
            if (OutlineDistance(tc, RollingNearest(tc, a, b)) < limit)
                return 0;
        }
        return 1;
    }

    if (!target->isCircle && s->isCircle)
    {
        double limit = s->radius + req - 1e-7;
        if (c.x + limit < target->lo.x || c.x - limit > target->hi.x ||
            c.y + limit < target->lo.y || c.y - limit > target->hi.y)
            return 1;
        return -AHClearance(&target->shape, c.x, c.y) >= limit;
    }

    DPoint d = OutlineSubtract(c, s->center);
    DPoint sLo = OutlinePoint(s->lo.x + d.x, s->lo.y + d.y);
    DPoint sHi = OutlinePoint(s->hi.x + d.x, s->hi.y + d.y);
    if (sHi.x + req < target->lo.x || sLo.x - req > target->hi.x ||
        sHi.y + req < target->lo.y || sLo.y - req > target->hi.y)
        return 1;

    DPoint s0 = OutlinePoint(s->shape.points[0].x + d.x, s->shape.points[0].y + d.y);
    if (SnapPointInside(&target->shape, s0))
        return 0;
    DPoint t0 = OutlineSubtract(target->shape.points[0], d);
    if (SnapPointInside(&s->shape, t0))
        return 0;

    int j, i, nt = target->shape.count, ns = s->shape.count;
    for (j = 0; j < nt; j++)
    {
        SnapEdgeBox eb = target->edges[j];
        if (eb.hi.x < sLo.x - req || eb.lo.x > sHi.x + req ||
            eb.hi.y < sLo.y - req || eb.lo.y > sHi.y + req)
            continue;
        DPoint ta = target->shape.points[j];
        DPoint tb = target->shape.points[(j + 1) % nt];
        for (i = 0; i < ns; i++)
        {
            DPoint sa = OutlinePoint(s->shape.points[i].x + d.x, s->shape.points[i].y + d.y);
            DPoint sb = OutlinePoint(s->shape.points[(i + 1) % ns].x + d.x, s->shape.points[(i + 1) % ns].y + d.y);
            if (fmax(sa.x, sb.x) < eb.lo.x - req || fmin(sa.x, sb.x) > eb.hi.x + req ||
                fmax(sa.y, sb.y) < eb.lo.y - req || fmin(sa.y, sb.y) > eb.hi.y + req)
                continue;
            if (req <= 1e-9)
            {
                if (FilletSegmentsIntersect(sa, sb, ta, tb))
                    return 0;
            }
            else
            {
                if (SnapSegSegDist(sa, sb, ta, tb) < req - 1e-7)
                    return 0;
            }
        }
    }
    return 1;
}

/* Snap small item S along ray q + t*u onto target T's outer boundary at signed offset. */
static DPoint SnapRayToOuter(const SnapItem *target, const SnapItem *s,
                             DPoint q, DPoint u, double offset)
{
    if (target->isCircle && s->isCircle)
    {
        double dist = target->radius + s->radius + offset;
        return OutlinePoint(target->center.x + dist * u.x,
                            target->center.y + dist * u.y);
    }

    double baseStep = fmax(1.0, 0.25 * s->radius);
    double tLo = 0.0;
    int stepCount;
    /* Handle non-convex small shapes whose centroid could already be clear at t = 0. */
    for (stepCount = 0; stepCount < 8 && SnapItemClearOfTarget(target, s, OutlinePoint(q.x + tLo * u.x, q.y + tLo * u.y), 0.0); stepCount++)
        tLo -= baseStep;

    double step = baseStep;
    double tHi = tLo + step;
    double maxReach = (s->radius + target->radius) * 8.0 + fabs(offset) + 1e5;
    while (!SnapItemClearOfTarget(target, s, OutlinePoint(q.x + tHi * u.x, q.y + tHi * u.y), 0.0))
    {
        tLo = tHi;
        if (stepCount > 16)
            step *= 2.0;
        tHi += step;
        stepCount++;
        if (tHi > maxReach)
            break;
    }

    int iter;
    for (iter = 0; iter < 30; iter++)
    {
        double mid = 0.5 * (tLo + tHi);
        DPoint cm = OutlinePoint(q.x + mid * u.x, q.y + mid * u.y);
        if (SnapItemClearOfTarget(target, s, cm, 0.0))
            tHi = mid;
        else
            tLo = mid;
    }
    double tTouch = tHi;
    double tFinal = tTouch;

    if (offset < -1e-7)
    {
        tFinal = tTouch + offset;
    }
    else if (offset > 1e-7)
    {
        double oLo = tTouch;
        double oStep = fmax(1.0, 0.25 * offset + 0.1 * s->radius);
        double oHi = tTouch + offset;
        int guard = 0;
        while (!SnapItemClearOfTarget(target, s, OutlinePoint(q.x + oHi * u.x, q.y + oHi * u.y), offset))
        {
            oLo = oHi;
            if (guard > 8)
                oStep *= 2.0;
            oHi += oStep;
            guard++;
            if (oHi > tTouch + offset * 4.0 + maxReach)
                break;
        }
        for (iter = 0; iter < 30; iter++)
        {
            double mid = 0.5 * (oLo + oHi);
            DPoint cm = OutlinePoint(q.x + mid * u.x, q.y + mid * u.y);
            if (SnapItemClearOfTarget(target, s, cm, offset))
                oHi = mid;
            else
                oLo = mid;
        }
        tFinal = oHi;
    }

    return OutlinePoint(q.x + tFinal * u.x, q.y + tFinal * u.y);
}

/* Compute nearest point on T and outward ray direction from p. */
static void SnapNearestRay(const SnapItem *target, DPoint p, DPoint *outQ, DPoint *outU)
{
    if (target->isCircle)
    {
        DPoint v = OutlineSubtract(p, target->center);
        double len = hypot(v.x, v.y);
        DPoint u = len > 1e-9 ? OutlinePoint(v.x / len, v.y / len) : OutlinePoint(1.0, 0.0);
        *outU = u;
        *outQ = OutlinePoint(target->center.x + target->radius * u.x,
                             target->center.y + target->radius * u.y);
        return;
    }

    int i, bestEdge = 0, n = target->shape.count;
    double bestDist = HUGE_VAL;
    DPoint foot = target->shape.points[0];
    for (i = 0; i < n; i++)
    {
        DPoint a = target->shape.points[i], b = target->shape.points[(i + 1) % n];
        DPoint q = RollingNearest(p, a, b);
        double d = OutlineDistance(p, q);
        if (d < bestDist)
        {
            bestDist = d;
            foot = q;
            bestEdge = i;
        }
    }

    double clr = AHClearance(&target->shape, p.x, p.y);
    DPoint u;
    if (bestDist > 1e-6)
    {
        DPoint v = clr > 0 ? OutlineSubtract(foot, p) : OutlineSubtract(p, foot);
        double len = hypot(v.x, v.y);
        u = OutlinePoint(v.x / len, v.y / len);
    }
    else
    {
        DPoint a = target->shape.points[bestEdge];
        DPoint b = target->shape.points[(bestEdge + 1) % n];
        DPoint e = OutlineSubtract(b, a);
        double len = hypot(e.x, e.y);
        u = len > 1e-9 ? OutlinePoint(e.y / len, -e.x / len) : OutlinePoint(1.0, 0.0);
    }
    *outQ = foot;
    *outU = u;
}

/* Build a C0-continuous generalized outer loop (edges + convex corner fans). */
static int SnapBuildLoop(const SnapItem *target, double refRadius, SnapLoop *loop)
{
    memset(loop, 0, sizeof(*loop));
    if (target->isCircle)
    {
        loop->isCircle = 1;
        loop->center = target->center;
        loop->radius = target->radius;
        loop->totalLen = 2.0 * M_PI * target->radius;
        return 1;
    }

    int n = target->shape.count, i;
    loop->spans = (SnapSpan *)malloc((size_t)(2 * n) * sizeof(*loop->spans));
    if (!loop->spans)
        return 0;

    double rCorner = fmax(1.0, refRadius);
    double s = 0;
    int count = 0;
    for (i = 0; i < n; i++)
    {
        DPoint prev = target->shape.points[(i + n - 1) % n];
        DPoint curr = target->shape.points[i];
        DPoint next = target->shape.points[(i + 1) % n];
        DPoint ePrev = OutlineSubtract(curr, prev);
        DPoint eCurr = OutlineSubtract(next, curr);
        double lPrev = hypot(ePrev.x, ePrev.y);
        double lCurr = hypot(eCurr.x, eCurr.y);
        if (lPrev < 1e-9 || lCurr < 1e-9)
            continue;

        DPoint dPrev = OutlinePoint(ePrev.x / lPrev, ePrev.y / lPrev);
        DPoint dCurr = OutlinePoint(eCurr.x / lCurr, eCurr.y / lCurr);
        double cross = OutlineCross(dPrev, dCurr);
        double dot = OutlineDot(dPrev, dCurr);
        if (cross > 1e-6)
        {
            double turn = atan2(cross, dot);
            if (turn > 1e-6)
            {
                SnapSpan sp = {0};
                sp.isCorner = 1;
                sp.a = curr;
                sp.ang0 = atan2(-dPrev.x, dPrev.y);
                sp.sweep = turn;
                sp.s0 = s;
                sp.len = rCorner * turn;
                loop->spans[count++] = sp;
                s += sp.len;
            }
        }

        SnapSpan edge = {0};
        edge.isCorner = 0;
        edge.a = curr;
        edge.b = next;
        edge.n = OutlinePoint(dCurr.y, -dCurr.x);
        edge.s0 = s;
        edge.len = lCurr;
        loop->spans[count++] = edge;
        s += edge.len;
    }
    loop->count = count;
    loop->totalLen = s;
    return count > 0 && s > 0;
}

static double SnapWrapParam(double s, double totalLen)
{
    double r = fmod(s, totalLen);
    if (r < 0)
        r += totalLen;
    return r;
}

static void SnapLoopEval(const SnapLoop *loop, double s, DPoint *outQ, DPoint *outU)
{
    double w = SnapWrapParam(s, loop->totalLen);
    if (loop->isCircle)
    {
        double ang = w / loop->radius;
        DPoint u = OutlinePoint(cos(ang), sin(ang));
        *outU = u;
        *outQ = OutlinePoint(loop->center.x + loop->radius * u.x,
                             loop->center.y + loop->radius * u.y);
        return;
    }

    int lo = 0, hi = loop->count - 1;
    while (lo < hi)
    {
        int mid = (lo + hi + 1) / 2;
        if (loop->spans[mid].s0 <= w)
            lo = mid;
        else
            hi = mid - 1;
    }
    const SnapSpan *sp = &loop->spans[lo];
    double frac = sp->len > 1e-12 ? fmax(0.0, fmin(1.0, (w - sp->s0) / sp->len)) : 0.0;
    if (sp->isCorner)
    {
        double ang = sp->ang0 + frac * sp->sweep;
        *outQ = sp->a;
        *outU = OutlinePoint(cos(ang), sin(ang));
    }
    else
    {
        *outQ = OutlinePoint(sp->a.x + frac * (sp->b.x - sp->a.x),
                             sp->a.y + frac * (sp->b.y - sp->a.y));
        *outU = sp->n;
    }
}

static double SnapLoopProject(const SnapLoop *loop, DPoint p)
{
    if (loop->isCircle)
    {
        double ang = atan2(p.y - loop->center.y, p.x - loop->center.x);
        if (ang < 0)
            ang += 2.0 * M_PI;
        return ang * loop->radius;
    }

    double bestDist = HUGE_VAL, bestS = 0.0;
    int i;
    for (i = 0; i < loop->count; i++)
    {
        const SnapSpan *sp = &loop->spans[i];
        if (!sp->isCorner)
        {
            DPoint ab = OutlineSubtract(sp->b, sp->a);
            double l2 = ab.x * ab.x + ab.y * ab.y;
            double t = l2 > 0 ? fmax(0.0, fmin(1.0, OutlineDot(OutlineSubtract(p, sp->a), ab) / l2)) : 0.0;
            DPoint q = OutlinePoint(sp->a.x + t * ab.x, sp->a.y + t * ab.y);
            double d = OutlineDistance(p, q);
            if (d < bestDist - 1e-7)
            {
                bestDist = d;
                bestS = sp->s0 + t * sp->len;
            }
        }
        else
        {
            DPoint v = OutlineSubtract(p, sp->a);
            double d = hypot(v.x, v.y);
            if (d <= bestDist + 1e-6 && d > 1e-9)
            {
                double delta = atan2(v.y, v.x) - sp->ang0;
                while (delta < -M_PI)
                    delta += 2.0 * M_PI;
                while (delta > M_PI)
                    delta -= 2.0 * M_PI;
                if (delta >= -1e-6 && delta <= sp->sweep + 1e-6)
                {
                    double alpha = fmax(0.0, fmin(sp->sweep, delta));
                    if (d < bestDist + 1e-6)
                    {
                        bestDist = d;
                        bestS = sp->s0 + (alpha / sp->sweep) * sp->len;
                    }
                }
            }
        }
    }
    return SnapWrapParam(bestS, loop->totalLen);
}

static DPoint SnapAtParam(const SnapItem *target, const SnapLoop *loop,
                          const SnapItem *s, double param, double offset)
{
    DPoint q, u;
    SnapLoopEval(loop, param, &q, &u);
    return SnapRayToOuter(target, s, q, u, offset);
}

typedef struct {
    int idx;
    double s;
} SnapSortEntry;

static int SnapCompareSortEntry(const void *a, const void *b)
{
    double da = ((const SnapSortEntry *)a)->s;
    double db = ((const SnapSortEntry *)b)->s;
    return da < db ? -1 : (da > db ? 1 : 0);
}

/* Snap items[0..count-1] onto target's outer boundary at signed offset.
   If autoDistribute != 0 and count >= 3, endpoints stay fixed at their snapped
   boundary positions and intermediate items equalize adjacent edge-to-edge gaps. */
static int SnapSolveAll(const SnapItem *target, SnapItem *items, int count,
                        double offset, int autoDistribute)
{
    int i;
    if (count <= 0)
        return 1;

    /* First compute direct radial/normal snap for every item. */
    for (i = 0; i < count; i++)
    {
        DPoint q, u;
        SnapNearestRay(target, items[i].center, &q, &u);
        items[i].targetCenter = SnapRayToOuter(target, &items[i], q, u, offset);
    }

    if (!autoDistribute || count < 3)
        return 1;

    double meanR = 0;
    for (i = 0; i < count; i++)
        meanR += items[i].radius;
    meanR /= count;

    SnapLoop loop;
    if (!SnapBuildLoop(target, meanR + fmax(0.0, offset), &loop))
        return 0;

    SnapSortEntry *entries = (SnapSortEntry *)malloc((size_t)count * sizeof(*entries));
    int *chain = (int *)malloc((size_t)count * sizeof(*chain));
    double *u = (double *)malloc((size_t)count * sizeof(*u));
    DPoint *centers = (DPoint *)malloc((size_t)count * sizeof(*centers));
    if (!entries || !chain || !u || !centers)
    {
        free(entries);
        free(chain);
        free(u);
        free(centers);
        SnapFreeLoop(&loop);
        return 0;
    }

    for (i = 0; i < count; i++)
    {
        entries[i].idx = i;
        entries[i].s = SnapLoopProject(&loop, items[i].center);
    }
    qsort(entries, (size_t)count, sizeof(*entries), SnapCompareSortEntry);

    /* Cut the closed boundary at the largest cyclic gap to identify the two endpoints. */
    int cutAfter = count - 1;
    double maxGap = (entries[0].s + loop.totalLen) - entries[count - 1].s;
    for (i = 0; i < count - 1; i++)
    {
        double gap = entries[i + 1].s - entries[i].s;
        if (gap > maxGap)
        {
            maxGap = gap;
            cutAfter = i;
        }
    }

    int startPos = (cutAfter + 1) % count;
    for (i = 0; i < count; i++)
    {
        SnapSortEntry e = entries[(startPos + i) % count];
        chain[i] = e.idx;
        u[i] = e.s;
        if (i > 0 && u[i] < u[i - 1])
            u[i] += loop.totalLen;
    }

    /* Fix both endpoints at their exact direct-snapped positions. */
    centers[0] = items[chain[0]].targetCenter;
    centers[count - 1] = items[chain[count - 1]].targetCenter;

    /* Align endpoint loop parameters with their snapped centers without changing the chosen arc. */
    double u0Proj = SnapLoopProject(&loop, centers[0]);
    double du0 = u0Proj - SnapWrapParam(u[0], loop.totalLen);
    if (du0 > loop.totalLen * 0.5) du0 -= loop.totalLen;
    if (du0 < -loop.totalLen * 0.5) du0 += loop.totalLen;
    u[0] += du0;

    double uEndProj = SnapLoopProject(&loop, centers[count - 1]);
    double duEnd = uEndProj - SnapWrapParam(u[count - 1], loop.totalLen);
    if (duEnd > loop.totalLen * 0.5) duEnd -= loop.totalLen;
    if (duEnd < -loop.totalLen * 0.5) duEnd += loop.totalLen;
    u[count - 1] += duEnd;
    if (u[count - 1] <= u[0] + 1e-6)
        u[count - 1] += loop.totalLen;

    /* Size-weighted initial distribution for fast convergence on mixed shapes. */
    double totalWeight = 0;
    for (i = 1; i < count; i++)
        totalWeight += fmax(1.0, items[chain[i - 1]].radius + items[chain[i]].radius);
    double accum = 0;
    double arcSpan = u[count - 1] - u[0];
    for (i = 1; i < count - 1; i++)
    {
        accum += fmax(1.0, items[chain[i - 1]].radius + items[chain[i]].radius);
        u[i] = u[0] + arcSpan * (accum / totalWeight);
        centers[i] = SnapAtParam(target, &loop, &items[chain[i]], u[i], offset);
    }

    /* Alternating Gauss-Seidel relaxation with backtracking and bisection fallback. */
    int maxSweeps = count <= 10 ? 40 : 90;
    int sweep;
    for (sweep = 0; sweep < maxSweeps; sweep++)
    {
        double maxMove = 0.0;
        int stepDir = (sweep % 2 == 0) ? 1 : -1;
        int kStart = (stepDir > 0) ? 1 : count - 2;
        int kEnd = (stepDir > 0) ? count - 1 : 0;
        int k;
        for (k = kStart; k != kEnd; k += stepDir)
        {
            const SnapItem *prevItem = &items[chain[k - 1]];
            const SnapItem *curItem = &items[chain[k]];
            const SnapItem *nextItem = &items[chain[k + 1]];

            double gL = SnapPairSignedGap(prevItem, centers[k - 1], curItem, centers[k]);
            double gR = SnapPairSignedGap(curItem, centers[k], nextItem, centers[k + 1]);
            double err = 0.5 * (gR - gL);
            if (fabs(err) < 0.02)
                continue;

            double loBound = u[k - 1] + 1e-4 * (u[k + 1] - u[k - 1]);
            double hiBound = u[k + 1] - 1e-4 * (u[k + 1] - u[k - 1]);
            double bestU = u[k];
            DPoint bestC = centers[k];
            double bestAbs = fabs(err);

            double scale = 1.0;
            int bt;
            for (bt = 0; bt < 5; bt++)
            {
                double candU = fmax(loBound, fmin(hiBound, u[k] + scale * err));
                if (fabs(candU - u[k]) < 1e-6)
                    break;
                DPoint candC = SnapAtParam(target, &loop, curItem, candU, offset);
                double cgL = SnapPairSignedGap(prevItem, centers[k - 1], curItem, candC);
                double cgR = SnapPairSignedGap(curItem, candC, nextItem, centers[k + 1]);
                double candAbs = fabs(0.5 * (cgR - cgL));
                if (candAbs < bestAbs)
                {
                    bestAbs = candAbs;
                    bestU = candU;
                    bestC = candC;
                    if (candAbs < 0.5 * fabs(err))
                        break;
                }
                scale *= 0.5;
            }

            if (bestAbs >= fabs(err) - 1e-6)
            {
                double bLo = loBound, bHi = hiBound;
                int bi;
                for (bi = 0; bi < 14; bi++)
                {
                    double mid = 0.5 * (bLo + bHi);
                    DPoint cm = SnapAtParam(target, &loop, curItem, mid, offset);
                    double mgL = SnapPairSignedGap(prevItem, centers[k - 1], curItem, cm);
                    double mgR = SnapPairSignedGap(curItem, cm, nextItem, centers[k + 1]);
                    double mErr = 0.5 * (mgR - mgL);
                    if (fabs(mErr) < bestAbs)
                    {
                        bestAbs = fabs(mErr);
                        bestU = mid;
                        bestC = cm;
                    }
                    if (mErr > 0)
                        bLo = mid;
                    else
                        bHi = mid;
                }
            }

            double move = fabs(bestU - u[k]);
            if (move > maxMove)
                maxMove = move;
            u[k] = bestU;
            centers[k] = bestC;
        }
        if (maxMove < 0.05)
            break;
    }

    for (i = 1; i < count - 1; i++)
        items[chain[i]].targetCenter = centers[i];

    free(entries);
    free(chain);
    free(u);
    free(centers);
    SnapFreeLoop(&loop);
    return 1;
}

#ifndef LEDIT_BOUNDARY_SNAP_GEOM_ONLY

static LLayer SnapFindWritableLayer(LCell cell, LObject obj)
{
    LFile file = LCell_GetFile(cell);
    LLayer layer = LObject_GetLayer(cell, obj);
    if (layer && OutputLayerIsWritable(layer))
        return layer;
    layer = LLayer_GetCurrent(file);
    if (layer && OutputLayerIsWritable(layer))
        return layer;
    for (layer = LLayer_GetList(file); layer != NULL; layer = LLayer_GetNext(layer))
        if (OutputLayerIsWritable(layer))
            return layer;
    return NULL;
}

static int SnapReadObject(LCell cell, LObject obj, SnapItem *item)
{
    memset(item, 0, sizeof(*item));
    item->object = obj;
    LShapeType shape = LObject_GetShape(obj);
    if (shape < LBox || shape > LPie)
        return 0;

    if (shape == LCircle)
    {
        LPoint c = LCircle_GetCenter(obj);
        LCoord r = LCircle_GetRadius(obj);
        if (r <= 0)
            return 0;
        item->isCircle = 1;
        item->center = OutlinePoint(c.x, c.y);
        item->radius = (double)r;
        if (!OutlineAppendArc(&item->shape, item->center, item->radius, 0.0, 2.0 * M_PI, 0.0, 0.5, 1))
            return 0;
        return SnapPrepareOutline(item);
    }

    if (shape == LTorus)
    {
        LTorusParams t;
        if (LTorus_GetParams(obj, &t) != LStatusOK || t.nOuterRadius <= 0)
            return 0;
        double start = t.dStartAngle * M_PI / 180.0;
        double stop = t.dStopAngle * M_PI / 180.0;
        double sweep = OutlineSignedSweep(start, stop, 1);
        if (sweep > 2.0 * M_PI - 1e-8 || sweep < 1e-8)
        {
            /* Full annulus: outer boundary is a circle of radius nOuterRadius. */
            item->isCircle = 1;
            item->center = OutlinePoint(t.ptCenter.x, t.ptCenter.y);
            item->radius = (double)t.nOuterRadius;
            if (!OutlineAppendArc(&item->shape, item->center, item->radius, 0.0, 2.0 * M_PI, 0.0, 0.5, 1))
                return 0;
            return SnapPrepareOutline(item);
        }
    }

    LLayer tempLayer = shape == LWire ? SnapFindWritableLayer(cell, obj) : NULL;
    if (shape == LWire && tempLayer == NULL)
        return 0;
    if (!ReadShapeOutline(cell, tempLayer, obj, &item->shape, 0.0, 0.25, 0.0))
        return 0;
    return SnapPrepareOutline(item);
}

void SnapShapesToOuterBoundary(void)
{
    LCell cell = LCell_GetVisible();
    LSelection selection = LSelection_GetList();
    if (!cell || !selection)
    {
        LDialog_AlertBox("Select one large shape and one or more small shapes.");
        return;
    }

    int totalSelected = CountSelectedObjects(selection);
    if (totalSelected < 2)
    {
        LDialog_AlertBox("Select at least one large shape and one small shape.");
        return;
    }

    SnapItem *all = (SnapItem *)calloc((size_t)totalSelected, sizeof(*all));
    if (!all)
    {
        LDialog_AlertBox("Out of memory reading selected shapes.");
        return;
    }

    int count = 0, unsupported = 0;
    for (; selection != NULL; selection = LSelection_GetNext(selection))
    {
        LObject obj = LSelection_GetObject(selection);
        if (obj && SnapReadObject(cell, obj, &all[count]))
            count++;
        else
        {
            SnapFreeItem(&all[count]);
            unsupported++;
        }
    }

    if (count < 2)
    {
        int i;
        for (i = 0; i < count; i++)
            SnapFreeItem(&all[i]);
        free(all);
        LDialog_AlertBox("Need at least two supported shapes (box, circle, polygon, wire, pie, or torus).");
        return;
    }

    LDialogItem fields[] = {
        {"Outer offset (um, +out/-in)", "0"},
        {"Auto-distribute (1=yes, 0=no)", "0"}
    };
    if (!LDialog_MultiLineInputBox("Snap shapes to outer boundary", fields, 2))
    {
        int i;
        for (i = 0; i < count; i++)
            SnapFreeItem(&all[i]);
        free(all);
        return;
    }

    LFile file = LCell_GetFile(cell);
    LCoord offsetCoord = 0;
    int autoDist = strcmp(fields[1].value, "1") == 0;
    if (!AHCoordinate(file, fields[0].value, &offsetCoord) ||
        (!autoDist && strcmp(fields[1].value, "0") != 0))
    {
        int i;
        for (i = 0; i < count; i++)
            SnapFreeItem(&all[i]);
        free(all);
        LDialog_AlertBox("Enter a valid signed offset in microns and 0 or 1 for auto-distribute.");
        return;
    }

    /* Largest-area shape is the fixed large target; all others are moved. */
    int targetIdx = 0, i;
    for (i = 1; i < count; i++)
        if (all[i].area > all[targetIdx].area)
            targetIdx = i;

    SnapItem target = all[targetIdx];
    SnapItem *smalls = (SnapItem *)malloc((size_t)(count - 1) * sizeof(*smalls));
    if (!smalls || !SnapBuildEdgeBoxes(&target))
    {
        free(smalls);
        for (i = 0; i < count; i++)
            SnapFreeItem(&all[i]);
        free(all);
        LDialog_AlertBox("Out of memory preparing target boundary.");
        return;
    }

    int smallCount = 0;
    for (i = 0; i < count; i++)
        if (i != targetIdx)
            smalls[smallCount++] = all[i];
    free(all);

    int ok = SnapSolveAll(&target, smalls, smallCount, (double)offsetCoord, autoDist);
    int outOfRange = 0;
    if (ok)
    {
        for (i = 0; i < smallCount; i++)
        {
            double dxD = round(smalls[i].targetCenter.x - smalls[i].center.x);
            double dyD = round(smalls[i].targetCenter.y - smalls[i].center.y);
            if (smalls[i].lo.x + dxD < -WORLD_MAX || smalls[i].hi.x + dxD > WORLD_MAX ||
                smalls[i].lo.y + dyD < -WORLD_MAX || smalls[i].hi.y + dyD > WORLD_MAX)
            {
                outOfRange++;
                continue;
            }
            TranslateObject(smalls[i].object, (long)dxD, (long)dyD);
        }
        LDisplay_Refresh();
    }

    SnapFreeItem(&target);
    for (i = 0; i < smallCount; i++)
        SnapFreeItem(&smalls[i]);
    free(smalls);

    if (!ok)
        LDialog_AlertBox("Could not compute boundary snap layout.");
    else if (unsupported > 0 || outOfRange > 0)
    {
        char msg[180];
        snprintf(msg, sizeof(msg),
                 "Moved %d shapes. Skipped %d unsupported and %d out-of-range objects.",
                 smallCount - outOfRange, unsupported, outOfRange);
        LDialog_AlertBox(msg);
    }
}

#endif
#endif
