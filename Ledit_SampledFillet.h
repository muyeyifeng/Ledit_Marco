#ifndef LEDIT_SAMPLED_FILLET_H
#define LEDIT_SAMPLED_FILLET_H

#define FILLET_SUPPORT_JOIN 2
#define FILLET_SUPPORT_FLAT 3

typedef struct
{
    int edge;
    int span;
    DPoint direction;
    DPoint offsetOrigin;
    double length;
    double distanceFromTip;
} FilletSupport;

typedef struct
{
    int incomingEdge, outgoingEdge;
    DPoint center;
    double startAngle, sweep, cost;
} SampledFillet;

int CollectFilletSupports(const LayoutOutline *outline, int tip, int direction,
                          double signedRadius, double reach, FilletSupport *supports)
{
    int index = tip, used = 0, span;
    int count = outline->count;
    double distance = 0;
    for (span = 1; span < count - 1 && distance <= reach; span++)
    {
        int next = (index + direction + count) % count;
        int edge = direction < 0 ? next : index;
        DPoint a = outline->points[edge];
        DPoint vector = OutlineSubtract(outline->points[(edge + 1) % count], a);
        double length = hypot(vector.x, vector.y);
        if (length <= 0)
            break;
        DPoint unit = OutlinePoint(vector.x / length, vector.y / length);
        FilletSupport support = {edge, span, unit,
                                 OutlinePoint(a.x - unit.y * signedRadius, a.y + unit.x * signedRadius),
                                 length, distance};
        supports[used++] = support;

        /* A cut through a rounded corner can consume the rest of that
           arc and land on the adjoining flat. Stop before the next arc. */
        if (outline->smooth[next]==FILLET_SUPPORT_FLAT &&
            length>OutlineDistance(outline->points[next],
                                   outline->points[(next+direction+count)%count])) break;
        if (outline->smooth[next] == FILLET_SUPPORT_JOIN ||
            (!CanExtendFilletSide(outline, next) && FilletTurnAt(outline, next) * signedRadius <= 0))
            break;
        distance += length;
        index = next;
    }
    return used;
}

double SampledArcStep(double radius, double step, double sweep)
{
    return fmax(step, fmin(SampledFilletChord(radius, step), 2 * radius * sin(fabs(sweep) / 2) * 0.999));
}

/* The offset of a sampled concave bend includes an arc around the shared
   vertex. A line-line intersection can miss both finite chords there.
   Intersect the other offset line with that arc, checking the normal cone
   of the vertex so the disk does not cross either adjacent chord. */
void TryVertexFillet(const LayoutOutline *s, FilletSupport a, FilletSupport b,
                     int incomingVertex, double signedRadius, double step, SampledFillet *best)
{
    FilletSupport line=incomingVertex ? b : a;
    int index=incomingVertex ? (a.edge+1)%s->count : b.edge;
    DPoint p=s->points[index];
    DPoint before=OutlineSubtract(p,s->points[(index+s->count-1)%s->count]);
    DPoint after=OutlineSubtract(s->points[(index+1)%s->count],p);
    if (OutlineCross(before,after)*signedRadius>=0) return;
    DPoint delta=OutlineSubtract(p,line.offsetOrigin);
    double radius=fabs(signedRadius),normal=OutlineCross(line.direction,delta);
    double disc=radius*radius-normal*normal;
    if (disc<0) return;
    int sign;
    for (sign=-1;sign<=1;sign+=2) {
        double t=OutlineDot(delta,line.direction)+sign*sqrt(disc);
        if (t<0 || t>line.length) continue;
        DPoint center=OutlinePoint(line.offsetOrigin.x+t*line.direction.x,
                                   line.offsetOrigin.y+t*line.direction.y);
        DPoint d=OutlineSubtract(center,p);
        if (OutlineDot(d,before)<0 || OutlineDot(d,after)>0) continue;
        DPoint tangent=OutlinePoint(d.y/signedRadius,-d.x/signedRadius);
        DPoint u=incomingVertex ? tangent : line.direction;
        DPoint v=incomingVertex ? line.direction : tangent;
        double sweep=atan2(OutlineCross(u,v),OutlineDot(u,v));
        if (sweep*signedRadius<=0) continue;
        double cost=a.distanceFromTip+b.distanceFromTip+(incomingVertex ? t : line.length-t);
        if (cost>=best->cost) continue;
        int segments=OutlineArcSegments(radius,sweep,SampledArcStep(radius,step,sweep),0);
        if (!segments || fabs(sweep)/segments>0.85*ROUNDED_MAX_TURN) continue;
        best->incomingEdge=a.edge;
        best->outgoingEdge=b.edge;
        best->center=center;
        best->startAngle=atan2(-u.x*signedRadius,u.y*signedRadius);
        best->sweep=sweep;
        best->cost=cost;
    }
}

int FindSampledFillet(const LayoutOutline *outline, int tip, double radius, double step,
                      FilletSupport *incoming, FilletSupport *outgoing, SampledFillet *best)
{
    double turn = FilletTurnAt(outline, tip);
    double signedRadius = turn > 0 ? radius : -radius;
    double reach = 3 * fmax(radius, radius * tan(fabs(turn) / 2)) + step;
    int incomingCount = CollectFilletSupports(outline, tip, -1, signedRadius, reach, incoming);
    int outgoingCount = CollectFilletSupports(outline, tip, 1, signedRadius, reach, outgoing);
    double tolerance = step / 2;
    best->cost = HUGE_VAL;
    int i, j;
    for (i = 0; i < incomingCount && incoming[i].distanceFromTip <= best->cost + tolerance; i++)
    {
        FilletSupport a = incoming[i];
        for (j = 0; j < outgoingCount; j++)
        {
            FilletSupport b = outgoing[j];
            if (a.span + b.span >= outline->count ||
                a.distanceFromTip + b.distanceFromTip > best->cost + tolerance)
                break;

            double cross = OutlineCross(a.direction, b.direction);
            if (cross * turn <= 0 || fabs(cross) < 1e-8)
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
    if (best->cost==HUGE_VAL) {
        for (i=0;i<incomingCount;i++) for (j=0;j<outgoingCount;j++) {
            FilletSupport a=incoming[i],b=outgoing[j];
            if (a.span+b.span>=outline->count) break;
            if (i) TryVertexFillet(outline,a,b,1,signedRadius,step,best);
            if (j) TryVertexFillet(outline,a,b,0,signedRadius,step,best);
        }
    }
    return best->cost != HUGE_VAL;
}

int StitchSampledFillet(const LayoutOutline *outline, LayoutOutline *output,
                        SampledFillet fillet, double radius, double step)
{
    output->count = 0;
    output->twiceArcArea = 0;
    double chord = SampledArcStep(radius, step, fillet.sweep);
    if (!OutlineAppendArc(output, fillet.center, radius, fillet.startAngle, fillet.sweep, chord, 0, 1))
        return 0;
    output->smooth[0] = FILLET_SUPPORT_JOIN;
    output->smooth[output->count - 1] = FILLET_SUPPORT_JOIN;

    DPoint start = output->points[0], end = output->points[output->count - 1];
    int count = outline->count;
    int first = (fillet.outgoingEdge + 1) % count;
    int last = fillet.incomingEdge;
    /* A join can fall just short of a source vertex. Drop redundant points
       there so the transition does not leave a sub-grid chord at either end. */
    while (first != last && OutlineDistance(end, outline->points[first]) < step)
        first = (first + 1) % count;
    while (last != first && OutlineDistance(start, outline->points[last]) < step)
        last = (last + count - 1) % count;

    int index;
    for (index = first;; index = (index + 1) % count)
    {
        if (!OutlineAppend(output, outline->points[index]))
            return 0;
        output->smooth[output->count - 1] = outline->smooth[index];
        if (index == last)
            break;
    }

    CloseLayoutOutline(output);
    return output->count >= 3 && RoundedOutlineIsSimple(output);
}

typedef struct
{
    int first, last;
} FilletSampleSpan;

/* Reduce grid jitter before using a sampled edge as a tangent. Every discarded
   vertex stays within the tolerance of the retained polyline. */
void SimplifyFilletSamples(LayoutOutline *outline, double tolerance)
{
    int count = outline->count;
    if (count < 4)
        return;
    unsigned char *keep = calloc(count, sizeof(*keep));
    FilletSampleSpan *stack = malloc((size_t)count * sizeof(*stack));
    if (keep == NULL || stack == NULL)
    {
        free(keep);
        free(stack);
        return;
    }

    /* Pick extremes instead of locking the arbitrary closing vertex. */
    int first = 0, split = 0, i;
    for (i = 1; i < count; i++)
    {
        DPoint p = outline->points[i], a = outline->points[first];
        if (p.x < a.x || (p.x == a.x && p.y < a.y))
            first = i;
    }
    double maximum = 0;
    for (i = 0; i < count; i++)
    {
        double d = OutlineDistance(outline->points[first], outline->points[i]);
        if (d > maximum)
        {
            maximum = d;
            split = i;
        }
    }
    if (first > split)
    {
        int tmp = first;
        first = split;
        split = tmp;
    }
    int pending = 0;
    stack[pending++] = (FilletSampleSpan){first, split};
    stack[pending++] = (FilletSampleSpan){split, count + first};
    keep[first] = keep[split] = 1;
    while (pending > 0)
    {
        FilletSampleSpan span = stack[--pending];
        DPoint start = outline->points[span.first % count];
        DPoint line = OutlineSubtract(outline->points[span.last % count], start);
        double lengthSquared = OutlineDot(line, line);
        double maxError = tolerance;
        int furthest = -1;
        for (i = span.first + 1; i < span.last; i++)
        {
            DPoint delta = OutlineSubtract(outline->points[i % count], start);
            double fraction = lengthSquared > 0 ?
                              fmax(0, fmin(1, OutlineDot(delta, line) / lengthSquared)) : 0;
            double error = hypot(delta.x - fraction * line.x, delta.y - fraction * line.y);
            if (error > maxError)
            {
                maxError = error;
                furthest = i;
            }
        }
        if (furthest >= 0)
        {
            keep[furthest % count] = 1;
            stack[pending++] = (FilletSampleSpan){span.first, furthest};
            stack[pending++] = (FilletSampleSpan){furthest, span.last};
        }
    }

    int retained = 0;
    for (i = 0; i < count; i++)
        retained += keep[i];
    if (retained >= 3)
    {
        int next = 0;
        for (i = 0; i < count; i++)
        {
            if (keep[i])
            {
                outline->points[next] = outline->points[i];
                outline->smooth[next++] = outline->smooth[i];
            }
        }
        outline->count = retained;
    }
    free(stack);
    free(keep);
}

double RoundSampledFilletCorners(const LayoutOutline *source, LayoutOutline *output,
                                 double requested, double minStep, double step)
{
    LayoutOutline working = {0}, candidate = {0};
    double applied = 0;
    if (!CopyFilletSamples(source, &working))
        goto cleanup;
    SimplifyFilletSamples(&working, 1.0);
    ThinFilletSamples(&working, minStep);
    double side = RollingOrientation(&working);
    double clearance = requested - RollingTolerance(requested, step);
    int pass;
    for (pass = 0; pass <= source->count; pass++)
    {
        /* Process the sharpest remaining bend first. A small bend is only
           exempt when a disk actually fits, even on a marked smooth sample. */
        int tip = -1, i;
        double largest = 0;
        for (i = 0; i < working.count; i++)
        {
            double turn = FilletTurnAt(&working, i);
            if (fabs(turn) <= largest || working.smooth[i] == FILLET_SUPPORT_JOIN)
                continue;
            if (fabs(turn) <= ROUNDED_MAX_TURN)
            {
                int interior = turn * side > 0;
                DPoint p = working.points[i], c;
                DPoint a = working.points[(i + working.count - 1) % working.count];
                double normal = atan2(p.y - a.y, p.x - a.x) + (interior ? side : -side) * M_PI / 2 + turn / 2;
                if (RollingCenter(&working, p, normal, requested, clearance, interior, &c))
                    continue;
            }
            tip = i;
            largest = fabs(turn);
        }
        if (tip < 0)
        {
            if (ValidateRoundedOutline(&working, minStep, 0) && RollingFit(&working, requested, step))
            {
                FreeLayoutOutline(output);
                *output = working;
                working.points = NULL;
                working.smooth = NULL;
                applied = requested;
            }
            break;
        }
        FilletSupport *supports = malloc(2 * (size_t)working.count * sizeof(*supports));
        if (supports == NULL)
            break;
        SampledFillet fillet;
        int found = FindSampledFillet(&working, tip, requested, step, supports,
                                      supports + working.count, &fillet) &&
                    StitchSampledFillet(&working, &candidate, fillet, requested, step);
        free(supports);
        if (!found)
            break;
        LayoutOutline previous = working;
        working = candidate;
        candidate = previous;
    }
cleanup:
    FreeLayoutOutline(&candidate);
    FreeLayoutOutline(&working);
    return applied;
}

#endif
