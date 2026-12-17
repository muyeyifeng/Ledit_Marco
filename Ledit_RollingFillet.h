#ifndef LEDIT_ROLLING_FILLET_H
#define LEDIT_ROLLING_FILLET_H

/* On a broad arc, chords near the minimum spacing oversample below grid accuracy. */
double SampledFilletChord(double radius, double minimum)
{
    return fmax(minimum, sqrt(radius));
}

/* Work on the final grid polygon. A disk against a tessellated arc can
   overlap a chord by its sagitta plus the rounding error of the grid. */
double RollingTolerance(double radius, double step)
{
    double halfChord = fmin(radius, SampledFilletChord(radius, step));
    return fmin(radius / 8, sqrt(2.0) + halfChord * halfChord /
                (radius + sqrt(fmax(0, radius * radius - halfChord * halfChord))));
}

DPoint RollingNearest(DPoint p, DPoint a, DPoint b)
{
    DPoint v = OutlineSubtract(b, a);
    double length2 = OutlineDot(v, v);
    double t = length2 > 0 ? OutlineDot(OutlineSubtract(p, a), v) / length2 : 0;
    t = fmax(0, fmin(1, t));
    return OutlinePoint(a.x + t * v.x, a.y + t * v.y);
}

/* A matching fillet may touch over a continuous run of chords. Two
   contacts separated on BOTH sides by a gap are a different case, e.g.
   a passage exactly one diameter wide. Start at the known contact p. */
int RollingSingleContact(const LayoutOutline *outline, int edge, DPoint center,
                         double radius, double clearance)
{
    double far = radius + 2 * (radius - clearance);
    int gap = 0, resumed = 0, i;
    for (i = 0; i < outline->count; i++)
    {
        int j = (edge + 1 + i) % outline->count;
        DPoint a = outline->points[j], b = outline->points[(j + 1) % outline->count];
        DPoint delta = OutlineSubtract(a, center);
        if (OutlineDot(delta, delta) > far * far)
        {
            if (resumed)
                return 0;
            gap = 1;
        }
        if (gap && center.x >= fmin(a.x, b.x) - radius && center.x <= fmax(a.x, b.x) + radius &&
            center.y >= fmin(a.y, b.y) - radius && center.y <= fmax(a.y, b.y) + radius)
        {
            DPoint v = OutlineSubtract(RollingNearest(center, a, b), center);
            if (OutlineDot(v, v) <= radius * radius + 1e-6)
                resumed = 1;
        }
    }
    return 1;
}

/* A blocking point q rules out an interval of center directions:
   |p + r*u - q| < clearance. Move to the nearer end, retaining the
   bounds imposed by earlier blockers. Always test whole segments. */
int RollingCenter(const LayoutOutline *outline, DPoint p, double normal,
                  double radius, double clearance, int interior, DPoint *center)
{
    double low = -M_PI / 2, high = M_PI / 2, angle = 0;
    int attempt, i;
    for (attempt = 0; attempt < 24; attempt++)
    {
        DPoint c = OutlineArcPoint(p, radius, normal + angle);
        DPoint blocker = p;
        double nearest = clearance * clearance;
        int inside = 0, blocked = 0;
        for (i = 0; i < outline->count; i++)
        {
            DPoint a = outline->points[i], b = outline->points[(i + 1) % outline->count];
            if ((a.y > c.y) != (b.y > c.y) &&
                c.x < a.x + (c.y - a.y) * (b.x - a.x) / (b.y - a.y))
                inside = !inside;
            if (c.x < fmin(a.x, b.x) - clearance || c.x > fmax(a.x, b.x) + clearance ||
                c.y < fmin(a.y, b.y) - clearance || c.y > fmax(a.y, b.y) + clearance)
                continue;
            DPoint q = RollingNearest(c, a, b);
            DPoint delta = OutlineSubtract(q, c);
            double d2 = OutlineDot(delta, delta);
            if (d2 < nearest)
            {
                nearest = d2;
                blocker = q;
                blocked = 1;
            }
        }
        if (!blocked)
        {
            *center = c;
            return inside == interior;
        }
        DPoint v = OutlineSubtract(blocker, p);
        double d = hypot(v.x, v.y);
        if (d <= 0)
            return 0;
        double cosine = (radius * radius + d * d - clearance * clearance) / (2 * radius * d);
        double width = acos(fmin(1, cosine)) + 1e-9;
        double offset = atan2(v.y, v.x) - normal - angle;
        double middle = angle + atan2(sin(offset), cos(offset));
        if (middle > angle)
            high = middle - width;
        else
            low = middle + width;
        if (low > high)
            return 0;
        angle = fmax(low, fmin(high, 0));
    }
    return 0;
}

/* The endpoint disks are clear. For a linear sweep the only remaining
   minima are obstacle vertices against the center path, or crossings.
   Split at a reflex bend if the center must follow a curved path. */
int RollingSpan(const LayoutOutline *outline, int edge, DPoint a, DPoint b, DPoint ca, DPoint cb,
                double normal, double radius, double clearance, int interior, int depth)
{
    int i;
    double travel = OutlineDistance(ca, cb);
    double tolerance = radius - clearance;
    double left = fmin(ca.x, cb.x) - radius, right = fmax(ca.x, cb.x) + radius;
    double bottom = fmin(ca.y, cb.y) - radius, top = fmax(ca.y, cb.y) + radius;
    for (i = 0; i < outline->count; i++)
    {
        DPoint p = outline->points[i], q = outline->points[(i + 1) % outline->count];
        if ((p.x < left && q.x < left) || (p.x > right && q.x > right) ||
            (p.y < bottom && q.y < bottom) || (p.y > top && q.y > top))
            continue;
        DPoint nearest = RollingNearest(p, ca, cb);
        DPoint v = OutlineSubtract(p, nearest);
        double d2 = OutlineDot(v, v);
        if (d2 >= clearance * clearance && !FilletSegmentsIntersect(ca, cb, p, q))
        {
            /* The second contact may be off-center, e.g. a short opposing
               ledge along a long face. Test its projection onto the sweep. */
            if (travel > 2 * tolerance && d2 <= radius * radius + 1e-6 &&
                OutlineDistance(nearest, ca) > tolerance && OutlineDistance(nearest, cb) > tolerance &&
                !RollingSingleContact(outline, edge, nearest, radius, clearance))
                return 0;
            continue;
        }
        DPoint mid = OutlinePoint((a.x + b.x) / 2, (a.y + b.y) / 2), cm;
        return depth < 12 && RollingCenter(outline, mid, normal, radius, clearance, interior, &cm) &&
               RollingSingleContact(outline, edge, cm, radius, clearance) &&
               RollingSpan(outline, edge, a, mid, ca, cm, normal, radius, clearance, interior, depth + 1) &&
               RollingSpan(outline, edge, mid, b, cm, cb, normal, radius, clearance, interior, depth + 1);
    }
    /* Parallel faces can have a second contact only in the interior of
       a straight span, even when both ends meet valid semicircular caps. */
    DPoint middle = OutlinePoint((ca.x + cb.x) / 2, (ca.y + cb.y) / 2);
    return travel <= 2 * tolerance ||
           RollingSingleContact(outline, edge, middle, radius, clearance);
}

double RollingOrientation(const LayoutOutline *outline)
{
    double area = 0;
    int i;
    for (i = 2; i < outline->count; i++)
        area += FilletOrientation(outline->points[0], outline->points[i-1], outline->points[i]);
    return area > 0 ? 1 : -1;
}

int RollingFitSide(const LayoutOutline *outline, double radius, double step, int interior)
{
    if (outline->count < 3 || radius <= 0)
        return 0;
    double side = RollingOrientation(outline) * (interior ? 1 : -1);
    double clearance = radius - RollingTolerance(radius, step);
    DPoint first = {0}, previous = {0}, center;
    int i;
    for (i = 0; i <= outline->count; i++)
    {
        int index = i % outline->count;
        DPoint a = outline->points[(index + outline->count - 1) % outline->count];
        DPoint b = outline->points[index];
        double normal = atan2(b.y - a.y, b.x - a.x) + side * M_PI / 2;
        if (i == outline->count)
            center = first;
        else if (!RollingCenter(outline, b, normal + FilletTurnAt(outline, index) / 2,
                                radius, clearance, interior, &center))
            return 0;
        if (i < outline->count && !RollingSingleContact(outline, index, center, radius, clearance))
            return 0;
        if (i == 0)
            first = center;
        else if (!RollingSpan(outline, i - 1, a, b, previous, center, normal, radius, clearance, interior, 0))
            return 0;
        previous = center;
    }
    return 1;
}

/* Check the complement as well: an interior disk alone cannot detect
   an unrounded recess or a second contact across a slot. */
int RollingFit(const LayoutOutline *outline, double radius, double step)
{
    return RollingFitSide(outline, radius, step, 1) &&
           RollingFitSide(outline, radius, step, 0);
}

#endif
