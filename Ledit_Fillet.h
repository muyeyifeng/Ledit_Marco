#ifndef LEDIT_FILLET_H
#define LEDIT_FILLET_H

#define ROUNDED_MAX_TURN (M_PI / 3 + 1e-8)

typedef struct
{
    double angle;
    double desiredTrim;
    double trim;
} LayoutFillet;

double FilletTurn(DPoint a, DPoint b, DPoint c)
{
    DPoint incoming = OutlineSubtract(b, a);
    DPoint outgoing = OutlineSubtract(c, b);
    return atan2(OutlineCross(incoming, outgoing), OutlineDot(incoming, outgoing));
}

double FilletOrientation(DPoint a, DPoint b, DPoint c)
{
    return OutlineCross(OutlineSubtract(b, a), OutlineSubtract(c, a));
}

int FilletSegmentsIntersect(DPoint a, DPoint b, DPoint c, DPoint d)
{
    if (fmax(a.x, b.x) < fmin(c.x, d.x) || fmax(c.x, d.x) < fmin(a.x, b.x) ||
        fmax(a.y, b.y) < fmin(c.y, d.y) || fmax(c.y, d.y) < fmin(a.y, b.y))
        return 0;

    double abc = FilletOrientation(a, b, c);
    double abd = FilletOrientation(a, b, d);
    double cda = FilletOrientation(c, d, a);
    double cdb = FilletOrientation(c, d, b);
    return ((abc <= 0 && abd >= 0) || (abc >= 0 && abd <= 0)) &&
           ((cda <= 0 && cdb >= 0) || (cda >= 0 && cdb <= 0));
}

typedef struct
{
    int index;
    double left, right;
} FilletEdge;

int CompareFilletEdges(const void *first, const void *second)
{
    double a = ((const FilletEdge *)first)->left;
    double b = ((const FilletEdge *)second)->left;
    return (a > b) - (a < b);
}

int RoundedOutlineIsSimple(const LayoutOutline *outline)
{
    int count = outline->count;
    FilletEdge *edges = malloc(count * sizeof(*edges));
    if (edges == NULL)
        return 0;

    int i, j;
    for (i = 0; i < count; i++)
    {
        double a = outline->points[i].x;
        double b = outline->points[(i + 1) % count].x;
        edges[i].index = i;
        edges[i].left = fmin(a, b);
        edges[i].right = fmax(a, b);
    }
    qsort(edges, count, sizeof(*edges), CompareFilletEdges);

    int simple = 1;
    for (i = 0; i < count && simple; i++)
    {
        int a = edges[i].index;
        int b = (a + 1) % count;
        for (j = i + 1; j < count && edges[j].left <= edges[i].right; j++)
        {
            int c = edges[j].index;
            int d = (c + 1) % count;
            if (b != c && a != d &&
                FilletSegmentsIntersect(outline->points[a], outline->points[b],
                                        outline->points[c], outline->points[d]))
            {
                simple = 0;
                break;
            }
        }
    }
    free(edges);
    return simple;
}

int ValidateRoundedOutline(LayoutOutline *outline, double minStep, int convexCircle)
{
    int count = outline->count;
    int i;
    if (count < 3)
        return 0;

    for (i = 0; i < count; i++)
    {
        DPoint *point = &outline->points[i];
        point->x = round(point->x);
        point->y = round(point->y);
        if (fabs(point->x) > WORLD_MAX || fabs(point->y) > WORLD_MAX)
            return 0;
    }

    for (i = 0; i < count; i++)
    {
        int next = (i + 1) % count;
        int previous = (i + count - 1) % count;
        DPoint a = outline->points[i];
        DPoint b = outline->points[next];
        if (OutlineDistance(a, b) < minStep ||
            fabs(FilletTurn(outline->points[previous], a, b)) > ROUNDED_MAX_TURN)
            return 0;
    }
    return OutlineArea(outline) > 0 && (convexCircle || RoundedOutlineIsSimple(outline));
}

int BuildRoundedOutline(const LayoutOutline *source, LayoutOutline *result,
                        LayoutFillet *corners, double radius, double step, int reserveSpan)
{
    int count = source->count;
    int i;
    result->count = 0;
    result->twiceArcArea = 0;

    for (i = 0; i < count; i++)
    {
        DPoint a = source->points[(i + count - 1) % count];
        DPoint b = source->points[i];
        DPoint c = source->points[(i + 1) % count];
        double turn = FilletTurn(a, b, c);
        if (fabs(turn) >= M_PI - 1e-6)
            return 0;
        if (source->smooth[i] || fabs(turn) < 1e-6)
            turn = 0;
        corners[i].angle = turn;
        corners[i].trim = corners[i].desiredTrim = radius * tan(fabs(turn) / 2);
    }

    /* Keep a grid-safe straight span, or let neighboring arcs meet at a single tangent point. */
    for (i = 0; i < count; i++)
    {
        int next = (i + 1) % count;
        double length = OutlineDistance(source->points[i], source->points[next]);
        double available = fmax(0, length - (reserveSpan ? step : 0));
        double demand = corners[i].desiredTrim + corners[next].desiredTrim;
        if (demand > available)
        {
            double ratio = available / demand;
            corners[i].trim = fmin(corners[i].trim, corners[i].desiredTrim * ratio);
            corners[next].trim = fmin(corners[next].trim, corners[next].desiredTrim * ratio);
        }
    }

    for (i = 0; i < count; i++)
    {
        DPoint b = source->points[i];
        double turn = corners[i].angle;
        if (turn == 0)
        {
            if (!OutlineAppend(result, b))
                return 0;
            continue;
        }

        double trim = corners[i].trim;
        DPoint incoming = OutlineSubtract(b, source->points[(i + count - 1) % count]);
        double length = hypot(incoming.x, incoming.y);
        if (trim <= 0 || length <= 0)
            return 0;
        incoming.x /= length;
        incoming.y /= length;
        DPoint start = OutlinePoint(b.x - incoming.x * trim, b.y - incoming.y * trim);
        double localRadius = trim / tan(fabs(turn) / 2);
        double signedRadius = turn > 0 ? localRadius : -localRadius;
        DPoint center = OutlinePoint(start.x - incoming.y * signedRadius,
                                     start.y + incoming.x * signedRadius);
        double startAngle = atan2(start.y - center.y, start.x - center.x);
        int segments = OutlineArcSegments(localRadius, turn, step, 0);
        if (segments == 0 || fabs(turn) / segments > ROUNDED_MAX_TURN ||
            !OutlineAppendArc(result, center, localRadius, startAngle, turn, step, 0, 1))
            return 0;
    }
    return 1;
}

int RefineRoundedOutline(LayoutOutline *outline, double radius, double minStep, double step)
{
    LayoutOutline refined = {0};
    int pass;
    for (pass = 0; pass < 3; pass++)
    {
        int i, sharp = 0;
        for (i = 0; i < outline->count; i++)
        {
            int previous = (i + outline->count - 1) % outline->count;
            int next = (i + 1) % outline->count;
            int smooth = fabs(FilletTurn(outline->points[previous], outline->points[i],
                                        outline->points[next])) <= ROUNDED_MAX_TURN;
            outline->smooth[i] = (unsigned char)smooth;
            sharp += !smooth;
        }
        if (sharp == 0)
            break;

        LayoutFillet *corners = malloc(outline->count * sizeof(*corners));
        if (corners == NULL)
            break;
        int rebuilt = BuildRoundedOutline(outline, &refined, corners, radius, step, 1);
        free(corners);
        if (!rebuilt)
            break;

        if (ValidateRoundedOutline(&refined, minStep, 0))
        {
            FreeLayoutOutline(outline);
            *outline = refined;
            return 1;
        }

        LayoutOutline previous = *outline;
        *outline = refined;
        refined = previous;
    }
    FreeLayoutOutline(&refined);
    return 0;
}

LObject WriteRoundedOutline(LCell cell, LLayer layer, const LayoutOutline *outline)
{
    LPoint *points = malloc(outline->count * sizeof(*points));
    if (points == NULL)
        return NULL;
    int i;
    for (i = 0; i < outline->count; i++)
        points[i] = LPoint_Set((LCoord)outline->points[i].x, (LCoord)outline->points[i].y);
    LObject created = LPolygon_New(cell, layer, points, outline->count);
    free(points);
    return created;
}

void PreserveTessellatedFillets(LayoutOutline *outline, double step)
{
    int count = outline->count;
    int i;
    for (i = 0; i < count; i++)
    {
        DPoint previous = outline->points[(i + count - 1) % count];
        DPoint point = outline->points[i];
        DPoint next = outline->points[(i + 1) % count];
        /* A saved polygon stores each arc chord as a straight edge. When a chord
           has room for only one minimum-length span, keep its gentle joins. */
        if (fabs(FilletTurn(previous, point, next)) <= ROUNDED_MAX_TURN &&
            fmin(OutlineDistance(previous, point), OutlineDistance(point, next)) < 2 * step)
            outline->smooth[i] = 1;
    }
}

void RemoveFilletVertex(LayoutOutline *outline, int index)
{
    int remaining = --outline->count - index;
    memmove(outline->points + index, outline->points + index + 1,
            remaining * sizeof(*outline->points));
    memmove(outline->smooth + index, outline->smooth + index + 1,
            remaining * sizeof(*outline->smooth));
}

double FilletTurnAt(const LayoutOutline *outline, int index)
{
    int count = outline->count;
    return FilletTurn(outline->points[(index + count - 1) % count], outline->points[index],
                      outline->points[(index + 1) % count]);
}

#include "Ledit_CrescentFillet.h"

int MergeCloseFilletCorners(LayoutOutline *outline, double radius, double step)
{
    int i = 0, changed = 0;
    while (i < outline->count && outline->count > 3)
    {
        int count = outline->count;
        int next = (i + 1) % count;
        DPoint a = outline->points[i], b = outline->points[next];
        DPoint incoming = OutlineSubtract(a, outline->points[(i + count - 1) % count]);
        DPoint outgoing = OutlineSubtract(outline->points[(i + 2) % count], b);
        DPoint gap = OutlineSubtract(b, a);
        double span = hypot(gap.x, gap.y);
        double incomingLength = hypot(incoming.x, incoming.y);
        double outgoingLength = hypot(outgoing.x, outgoing.y);
        double firstTurn = FilletTurnAt(outline, i), secondTurn = FilletTurnAt(outline, next);
        double combinedTurn = fabs(firstTurn + secondTurn);

        double trimDemand = radius * (tan(fabs(firstTurn) / 2) + tan(fabs(secondTurn) / 2));
        int close = fmin(fabs(firstTurn), fabs(secondTurn)) >= M_PI / 12 &&
                    fmin(incomingLength, outgoingLength) >= 1.5 * span &&
                    span < trimDemand + step;

        /* Replace a short face between two turns in the same direction with
           the intersection of the two longer supporting edges. */
        if (close && firstTurn * secondTurn > 0 && combinedTurn < M_PI - 1e-6)
        {
            double cross = OutlineCross(incoming, outgoing);
            double alongIncoming = OutlineCross(gap, outgoing) / cross;
            double alongOutgoing = OutlineCross(gap, incoming) / cross;
            double reach = fmax(2 * fmax(span, step),
                                fmin(radius, 0.25 * fmin(incomingLength, outgoingLength)));
            if (alongIncoming >= 0 && alongOutgoing <= 0 &&
                alongIncoming * incomingLength <= reach && -alongOutgoing * outgoingLength <= reach)
            {
                outline->points[i] = OutlinePoint(a.x + alongIncoming * incoming.x,
                                                  a.y + alongIncoming * incoming.y);
                outline->smooth[i] = 0;
                RemoveFilletVertex(outline, next);
                changed = 1;
                if (next == 0)
                    i = 0;
                continue;
            }
        }
        else if (close && firstTurn * secondTurn < 0 && span < 2 * step)
        {
            /* Opposite turns can form a short jog between parallel edges.
               Spread the transition along the edges while keeping its anchors. */
            double reach = fmin(radius, 0.25 * fmin(incomingLength, outgoingLength));
            DPoint start = OutlinePoint(a.x - incoming.x * reach / incomingLength,
                                        a.y - incoming.y * reach / incomingLength);
            DPoint end = OutlinePoint(b.x + outgoing.x * reach / outgoingLength,
                                      b.y + outgoing.y * reach / outgoingLength);
            DPoint bridge = OutlineSubtract(end, start);
            double startTurn = fabs(atan2(OutlineCross(incoming, bridge), OutlineDot(incoming, bridge)));
            double endTurn = fabs(atan2(OutlineCross(bridge, outgoing), OutlineDot(bridge, outgoing)));
            if (OutlineDistance(start, end) >= step &&
                startTurn < fabs(firstTurn) && endTurn < fabs(secondTurn))
            {
                outline->points[i] = start;
                outline->points[next] = end;
                outline->smooth[i] = startTurn <= M_PI / 12;
                outline->smooth[next] = endTurn <= M_PI / 12;
                changed = 1;
                i++;
            }
        }
        i++;
    }
    return changed;
}

int ThinFilletSamples(LayoutOutline *outline, double minStep)
{
    int changed = 0, i = 0;
    while (i < outline->count && outline->count > 3)
    {
        int next = (i + 1) % outline->count;
        if (OutlineDistance(outline->points[i], outline->points[next]) < minStep)
        {
            double turn = fabs(FilletTurnAt(outline, i)), nextTurn = fabs(FilletTurnAt(outline, next));
            int drop = turn < nextTurn ? i : next;
            double smallerTurn = fmin(turn, nextTurn);
            if (outline->smooth[drop] || smallerTurn <= M_PI / 4)
            {
                RemoveFilletVertex(outline, drop);
                changed = 1;
                if (drop == 0)
                    i = 0;
                else if (drop == i)
                    i--;
                continue;
            }
        }
        i++;
    }
    return changed;
}

int CanExtendFilletSide(const LayoutOutline *outline, int neighbor)
{
    double limit = outline->smooth[neighbor] ? M_PI / 4 : M_PI / 6;
    return fabs(FilletTurnAt(outline, neighbor)) <= limit;
}

int ExtendSharpFilletSides(LayoutOutline *outline, double step)
{
    int changed = 0, i = 0;
    while (i < outline->count && outline->count > 3)
    {
        int count = outline->count;
        double turn = fabs(FilletTurnAt(outline, i));
        if (turn <= ROUNDED_MAX_TURN || turn >= M_PI - 1e-6)
        {
            i++;
            continue;
        }

        /* A tessellated crescent can have many small chords next to a genuine
           cusp. Use a longer chord on each side so a fillet can span that cusp. */
        double segments = ceil(turn / (0.9 * M_PI / 3));
        double trim = step * tan(turn / 2) / (2 * sin(turn / (2 * segments)));
        double requiredLength = 1.2 * trim + step;
        int previous = (i + count - 1) % count, next = (i + 1) % count;
        double incomingLength = OutlineDistance(outline->points[i], outline->points[previous]);
        double outgoingLength = OutlineDistance(outline->points[i], outline->points[next]);
        int extendPrevious = incomingLength < requiredLength && CanExtendFilletSide(outline, previous);
        int extendNext = outgoingLength < requiredLength && CanExtendFilletSide(outline, next);
        if (!extendPrevious && !extendNext)
        {
            i++;
            continue;
        }

        int drop = extendPrevious && (!extendNext || incomingLength <= outgoingLength) ? previous : next;
        RemoveFilletVertex(outline, drop);
        if (drop < i)
            i--;
        changed = 1;
    }
    return changed;
}

#include "Ledit_RollingFillet.h"

DPoint FilletGridPoint(DPoint p, int index)
{
    return OutlinePoint(round(p.x) + index % 3 - 1, round(p.y) + index / 3 - 1);
}

/* A local snap can use up the next chord's spacing. Find the minimum
   total squared displacement over the closed chain of 3x3 grid choices.
   Start after a long edge when possible so closure is automatic. */
int SnapShortFilletChords(LayoutOutline *outline, double minimum)
{
    int n = outline->count, i, j, k, start = 0, independent = 0;
    if (n < 3 || n > INT_MAX / 9)
        return 0;
    for (i = 0; i < n; i++)
        if (OutlineDistance(outline->points[i], outline->points[(i+1)%n]) > minimum + 2*sqrt(2.0))
        {
            start = (i+1)%n;
            independent = 1;
            break;
        }
    unsigned char *parent = malloc((size_t)n * 9);
    DPoint *best = malloc(n * sizeof(*best));
    double bestCost = HUGE_VAL;
    if (parent != NULL && best != NULL)
    {
        int seed;
        for (seed = 0; seed < (independent ? 1 : 9); seed++)
        {
            double cost[9] = {0};
            for (i = 0; i < n; i++)
            {
                DPoint p = outline->points[(start+i)%n];
                DPoint prev = outline->points[(start+i+n-1)%n];
                double next[9];
                for (j = 0; j < 9; j++)
                {
                    next[j] = HUGE_VAL;
                    DPoint v = FilletGridPoint(p, j);
                    DPoint delta = OutlineSubtract(v, p);
                    double error = OutlineDot(delta, delta);
                    if (error > 2 || (!independent && i == 0 && j != seed))
                        continue;
                    if (i == 0)
                        next[j] = error;
                    else for (k = 0; k < 9; k++)
                    {
                        if (cost[k] + error >= next[j] ||
                            OutlineDistance(FilletGridPoint(prev, k), v) < minimum)
                            continue;
                        next[j] = cost[k] + error;
                        parent[9*i+j] = (unsigned char)k;
                    }
                }
                memcpy(cost, next, sizeof(cost));
            }
            for (j = 0; j < 9; j++)
            {
                if (cost[j] >= bestCost || (!independent &&
                    OutlineDistance(FilletGridPoint(outline->points[n-1], j),
                                    FilletGridPoint(outline->points[0], seed)) < minimum))
                    continue;
                bestCost = cost[j];
                k = j;
                for (i = n-1; i >= 0; i--)
                {
                    int vertex = (start+i)%n;
                    best[vertex] = FilletGridPoint(outline->points[vertex], k);
                    if (i > 0)
                        k = parent[9*i+k];
                }
            }
        }
        if (bestCost < HUGE_VAL)
            memcpy(outline->points, best, n * sizeof(*best));
    }
    free(parent);
    free(best);
    return bestCost < HUGE_VAL;
}

int TryRoundedFillets(const LayoutOutline *input, LayoutOutline *output, LayoutFillet *corners,
                      double radius, double minStep, double step)
{
    /* Near the spacing limit a conservative grid allowance can cost
       an entire chord. Retry at the true minimum and check the snapped result. */
    int attempt, attempts = radius < 4 * step ? 6 : 2;
    for (attempt = 0; attempt < attempts; attempt++)
    {
        double minimum = attempt < 2 ? step : (attempt < 4 ? minStep : fmax(1, minStep - sqrt(2.0)));
        double chord = SampledFilletChord(radius, minimum);
        if (!BuildRoundedOutline(input, output, corners, radius, chord, 1 - attempt % 2))
            continue;
        CloseLayoutOutline(output);
        if (attempt >= 2 && !SnapShortFilletChords(output, minStep))
            continue;
        if ((ValidateRoundedOutline(output, minStep, 0) ||
             RefineRoundedOutline(output, radius, minStep, step)) && RollingFit(output, radius, step))
            return 1;
    }
    return 0;
}

int TryNarrowFilletCap(const LayoutOutline *outline, int tip, LayoutOutline *capped,
                       double radiusLimit, double step, int widest, double *appliedRadius)
{
    int count = outline->count;
    int first = (tip + count - 1) % count, last = (tip + 1) % count;
    double beforeLength = OutlineDistance(outline->points[tip], outline->points[first]);
    double afterLength = OutlineDistance(outline->points[tip], outline->points[last]);
    double perimeter = 0;
    int i;
    for (i = 0; i < count; i++)
        perimeter += OutlineDistance(outline->points[i], outline->points[(i + 1) % count]);

    int trimmed = 1, bestFirst = -1, bestLast = -1;
    double bestRadius = 0, bestStart = 0, bestSweep = 0;
    DPoint bestCenter = OutlinePoint(0, 0);
    /* Keep the search local so rounding does not remove the main body of a crescent. */
    while (trimmed + 3 < count && (!widest || beforeLength + afterLength <= 0.16 * perimeter))
    {
        int before = (first + count - 1) % count, after = (last + 1) % count;
        DPoint a = outline->points[first], b = outline->points[last];
        DPoint center = OutlinePoint((a.x + b.x) / 2, (a.y + b.y) / 2);
        double radius = OutlineDistance(a, b) / 2;
        int segments = OutlineArcSegments(radius, M_PI, step, 0);
        if (radius > bestRadius && radius <= radiusLimit && segments >= 4)
        {
            DPoint incoming = OutlineSubtract(a, outline->points[before]);
            DPoint radial = OutlineSubtract(a, center);
            double startAngle = atan2(radial.y, radial.x);
            double sweep = OutlineCross(radial, incoming) > 0 ? M_PI : -M_PI;
            DPoint firstSample = OutlineArcPoint(center, radius, startAngle + sweep / segments);
            DPoint lastSample = OutlineArcPoint(center, radius, startAngle + sweep * (segments - 1) / segments);
            /* Leave margin for the change in direction after grid rounding. */
            if (fabs(FilletTurn(outline->points[before], a, firstSample)) < 0.85 * ROUNDED_MAX_TURN &&
                fabs(FilletTurn(lastSample, b, outline->points[after])) < 0.85 * ROUNDED_MAX_TURN)
            {
                bestFirst = first;
                bestLast = last;
                bestRadius = radius;
                bestCenter = center;
                bestStart = startAngle;
                bestSweep = sweep;
                if (!widest || radiusLimit - radius <= step / 2)
                    break;
            }
        }

        int canGrowBefore = CanExtendFilletSide(outline, first);
        int canGrowAfter = CanExtendFilletSide(outline, last);
        if (!canGrowBefore && !canGrowAfter)
            break;
        if (canGrowBefore && (!canGrowAfter || beforeLength <= afterLength))
        {
            beforeLength += OutlineDistance(a, outline->points[before]);
            first = before;
        }
        else
        {
            afterLength += OutlineDistance(b, outline->points[after]);
            last = after;
        }
        trimmed++;
    }
    if (bestFirst < 0)
        return 0;

    capped->count = 0;
    capped->twiceArcArea = 0;
    for (i = bestLast;; i = (i + 1) % count)
    {
        if (!OutlineAppend(capped, outline->points[i]))
            return 0;
        capped->smooth[capped->count - 1] = outline->smooth[i] || i == bestFirst || i == bestLast;
        if (i == bestFirst)
            break;
    }
    *appliedRadius = bestRadius;
    return OutlineAppendArc(capped, bestCenter, bestRadius, bestStart, bestSweep, step, 0, 0);
}

int CapNarrowFilletTips(LayoutOutline *outline, double radiusLimit, double step, int widest,
                        double *smallestRadius)
{
    LayoutOutline capped = {0};
    int tip = 0, changed = 0;
    *smallestRadius = HUGE_VAL;
    while (tip < outline->count)
    {
        int previous = (tip + outline->count - 1) % outline->count;
        int next = (tip + 1) % outline->count;
        double applied;
        if (fabs(FilletTurnAt(outline, tip)) >= (widest ? 0.75 : 0.85) * M_PI &&
            CanExtendFilletSide(outline, previous) && CanExtendFilletSide(outline, next) &&
            TryNarrowFilletCap(outline, tip, &capped, radiusLimit, step, widest, &applied))
        {
            *smallestRadius = fmin(*smallestRadius, applied);
            LayoutOutline previous = *outline;
            *outline = capped;
            capped = previous;
            changed = 1;
            /* The new polygon begins just after the cap. Check any other tips. */
            tip = 0;
        }
        else
            tip++;
    }
    FreeLayoutOutline(&capped);
    return changed;
}

int CopyFilletSamples(const LayoutOutline *input, LayoutOutline *output)
{
    if (output->capacity < input->count)
    {
        output->count = 0;
        int i;
        for (i = 0; i < input->count; i++)
        {
            if (!OutlineAppend(output, input->points[i]))
                return 0;
        }
    }

    output->count = input->count;
    output->twiceArcArea = 0;
    memcpy(output->points, input->points, input->count * sizeof(*input->points));
    memcpy(output->smooth, input->smooth, input->count * sizeof(*input->smooth));
    return 1;
}

#include "Ledit_SampledFillet.h"

int HasConcaveFilletBoundary(const LayoutOutline *outline)
{
    /* Integrate signed turns to distinguish curved recesses from grid jitter. */
    double positive = 0, negative = 0;
    int positiveBend = 0, negativeBend = 0;
    int i;
    for (i = 0; i < 2 * outline->count; i++)
    {
        double turn = FilletTurnAt(outline, i % outline->count);
        positive = fmax(0, positive + turn);
        negative = fmin(0, negative + turn);
        positiveBend |= positive > M_PI / 4;
        negativeBend |= negative < -M_PI / 4;
        if (positiveBend && negativeBend)
            return 1;
    }
    return 0;
}

/* Leave the raw outline intact for re-rounding. One database unit covers
   the transverse jitter of points snapped to the design grid. */
int PrepareFilletContour(const LayoutOutline *input, LayoutOutline *clean)
{
    if (!CopyFilletSamples(input, clean))
        return 0;
    SimplifyFilletSamples(clean, 1.0);
    if (clean->count < 3 || !RoundedOutlineIsSimple(clean) ||
        RollingOrientation(clean) != RollingOrientation(input))
        return 0;
    return 1;
}

double FilletFreeSpan(DPoint a, DPoint b, DPoint c, DPoint d, double radius)
{
    double first = FilletTurn(a, b, c), last = FilletTurn(b, c, d);
    return OutlineDistance(b, c) - radius * (tan(fabs(first) / 2) + tan(fabs(last) / 2));
}

DPoint FilletSlide(DPoint p, DPoint toward, double distance)
{
    double t = distance / OutlineDistance(p, toward);
    return OutlinePoint(p.x + t * (toward.x - p.x), p.y + t * (toward.y - p.y));
}

/* Two or three alternating turns can compete for the same short edge.
   Keep the peak and the directions of the two outside lines. Slide the
   shoulders along those lines only as far as needed for full-radius arcs.
   A three-turn group handles both sides together, independent of winding. */
int FitFilletTransition(LayoutOutline *outline, int start, int peak,
                        double radius, double step)
{
    int n = outline->count;
    int left = (start + n - 1) % n, mid = (start + 1) % n;
    int end = (mid + peak) % n, right = (end + 1) % n;
    if (n < 4 + peak || outline->smooth[start] || outline->smooth[mid] || outline->smooth[end])
        return 0;
    DPoint a = outline->points[left], b = outline->points[start], c = outline->points[mid];
    DPoint d = outline->points[end], e = outline->points[right];
    double first = FilletTurnAt(outline, start), last = FilletTurnAt(outline, end);
    double turn = FilletTurnAt(outline, mid);
    if (first * turn >= 0 || (peak && last * turn >= 0))
        return 0;
    double before = FilletFreeSpan(a, b, c, peak ? d : e, radius);
    double after = peak ? FilletFreeSpan(b, c, d, e, radius) : before;
    if (fmin(before, after) >= step || (peak && fmax(before, after) >= step))
        return 0;

    /* Do not consume a neighbouring corner's tangent or reverse a bend. */
    double leftRoom = OutlineDistance(a, b) - step - radius * tan(fabs(FilletTurnAt(outline, left)) / 2);
    double rightRoom = OutlineDistance(d, e) - step - radius * tan(fabs(FilletTurnAt(outline, right)) / 2);
    double low = 0, high = fmin(radius, fmin(leftRoom, rightRoom));
    if (high <= 0)
        return 0;
    int iteration;
    for (iteration = 0; iteration < 32; iteration++)
    {
        double move = (low + high) / 2;
        DPoint u = FilletSlide(b, a, move), v = FilletSlide(d, e, move);
        double gap = peak ? fmin(FilletFreeSpan(a, u, c, v, radius),
                                 FilletFreeSpan(u, c, v, e, radius)) :
                            FilletFreeSpan(a, u, v, e, radius);
        if (gap < step)
            low = move;
        else
            high = move;
    }
    DPoint u = FilletSlide(b, a, high), v = FilletSlide(d, e, high);
    double t1 = FilletTurn(a, u, peak ? c : v), t2 = FilletTurn(peak ? c : u, v, e);
    if (first * t1 <= 0 || last * t2 <= 0 || (peak && turn * FilletTurn(u, c, v) <= 0) ||
        high + radius * tan(fabs(t1) / 2) > leftRoom ||
        high + radius * tan(fabs(t2) / 2) > rightRoom ||
        FilletFreeSpan(a, u, peak ? c : v, peak ? v : e, radius) < step ||
        (peak && FilletFreeSpan(u, c, v, e, radius) < step))
        return 0;
    outline->points[start] = u;
    outline->points[end] = v;
    return 1;
}

/* A pointed cap may consist of several same-direction bends. When its
   entire width is below a diameter, preserve its extremum as the virtual
   tip. Only combine a single lobe bounded by collinear exterior edges. */
int GroupFilletPeak(LayoutOutline *outline, int start, double radius, double step)
{
    int n = outline->count, left = (start + n - 1) % n;
    DPoint a = outline->points[left], b = outline->points[start];
    DPoint axis = OutlineSubtract(b, a);
    double len = hypot(axis.x, axis.y), turn = FilletTurnAt(outline, start);
    if (len <= step || fabs(turn) < 1e-6)
        return 0;
    axis.x /= len;
    axis.y /= len;
    int i, tip = -1;
    double height = 0, last = 0;
    for (i = 1; i < n - 2; i++)
    {
        int j = (start + i) % n;
        DPoint p = OutlineSubtract(outline->points[j], b);
        double x = OutlineDot(axis, p), y = OutlineCross(axis, p);
        if (x < last - 2 || x >= 2 * radius || fabs(y) >= 2 * radius)
            return 0;
        last = x;
        if (turn * FilletTurnAt(outline, j) > 0)
        {
            DPoint q = outline->points[(j + 1) % n];
            DPoint d = outline->points[j];
            if (i < 3 || tip < 0 || OutlineDot(axis, OutlineSubtract(q, d)) <= step ||
                height < step || OutlineDistance(b, RollingNearest(b, a, q)) > sqrt(2.0) ||
                OutlineDistance(d, RollingNearest(d, a, q)) > sqrt(2.0))
                return 0;
            DPoint apex = outline->points[tip];
            /* A plateau is not a pointed tip. Do not turn a flat pad
               into an asymmetric spike by retaining just one endpoint. */
            int k;
            for (k = 1; k < i; k++)
            {
                int index = (start + k) % n;
                DPoint delta = OutlineSubtract(outline->points[index], b);
                if (index != tip && height - fabs(OutlineCross(axis, delta)) <= sqrt(2.0))
                    return 0;
            }
            for (k = 1; k < i - 1; k++)
            {
                int drop = (start + 1) % outline->count;
                RemoveFilletVertex(outline, drop);
                if (drop == 0)
                    start--;
            }
            int mid = (start + 1) % outline->count;
            outline->points[mid] = apex;
            outline->smooth[mid] = 0;
            return 1;
        }
        if (turn * y < 0)
            return 0;
        if (fabs(y) > height)
        {
            tip = j;
            height = fabs(y);
        }
    }
    return 0;
}

int FitFilletTransitions(LayoutOutline *outline, double radius, double step)
{
    int peak, i, changed = 0;
    for (i = 0; i < outline->count; i++)
        if (GroupFilletPeak(outline, i, radius, step))
        {
            changed = 1;
            i = -1;
        }
    for (peak = 1; peak >= 0; peak--)
        for (i = 0; i < outline->count; i++)
            changed |= FitFilletTransition(outline, i, peak, radius, step);
    return changed && RoundedOutlineIsSimple(outline);
}

/* Clip the feasible disk centers against one inward-offset supporting line. */
int ClipFilletCenters(const LayoutOutline *input, LayoutOutline *result,
                      DPoint a, DPoint b, double side, double radius)
{
    double length = OutlineDistance(a, b);
    if (length <= 0)
        return 0;
    result->count = 0;
    DPoint p = input->points[input->count - 1];
    double d = side * FilletOrientation(a, b, p) / length - radius;
    int i;
    for (i = 0; i < input->count; i++)
    {
        DPoint q = input->points[i];
        double e = side * FilletOrientation(a, b, q) / length - radius;
        if ((d < 0) != (e < 0))
        {
            double t = d / (d - e);
            if (!OutlineAppend(result, OutlinePoint(p.x + t * (q.x - p.x), p.y + t * (q.y - p.y))))
                return 0;
        }
        if (e >= 0 && !OutlineAppend(result, q))
            return 0;
        p = q;
        d = e;
    }
    CloseLayoutOutline(result);
    return result->count >= 3;
}

/* Convex opening: an entire chain of short chords can disappear in the
   inward offset. Each remaining center vertex generates one full-radius
   arc, joined to its neighbors by common external tangents. */
int RoundConvexFillet(const LayoutOutline *input, LayoutOutline *output,
                      double radius, double minStep, double step)
{
    LayoutOutline centers = {0}, scratch = {0};
    double side = RollingOrientation(input);
    int i, valid = 0;
    for (i = 0; i < input->count; i++)
        if (side * FilletTurnAt(input, i) < -1e-9)
            return 0;
    if (!CopyFilletSamples(input, &centers))
        goto cleanup;
    for (i = 0; i < input->count; i++)
    {
        if (!ClipFilletCenters(&centers, &scratch, input->points[i],
                               input->points[(i + 1) % input->count], side, radius))
            goto cleanup;
        LayoutOutline swap = centers;
        centers = scratch;
        scratch = swap;
    }
    output->count = 0;
    output->twiceArcArea = 0;
    for (i = 0; i < centers.count; i++)
    {
        DPoint c = centers.points[i], p = centers.points[(i + centers.count - 1) % centers.count];
        double start = atan2(c.y - p.y, c.x - p.x) - side * M_PI / 2;
        double sweep = FilletTurnAt(&centers, i);
        if (side * sweep < -1e-8)
            goto cleanup;
        if (!OutlineAppend(output, OutlineArcPoint(c, radius, start)))
            goto cleanup;
        if (fabs(sweep) > 1e-9)
        {
            double chord = SampledArcStep(radius, step, sweep);
            if (OutlineArcSegments(radius, sweep, chord, 0) > 0 &&
                !OutlineAppendArc(output, c, radius, start, sweep, chord, 0, 1))
                goto cleanup;
        }
    }
    output->twiceArcArea = 0;
    ThinFilletSamples(output, step);
    valid = ValidateRoundedOutline(output, minStep, 0) && RollingFit(output, radius, step);
cleanup:
    FreeLayoutOutline(&centers);
    FreeLayoutOutline(&scratch);
    return valid;
}

/* The sign of the turn selects the side of the supporting lines. This
   puts the disk inside a convex bend and outside a recess in either winding. */
int RollingJoin(const LayoutOutline *input, int first, int last, double turn,
                double radius, SampledFillet *join)
{
    DPoint a = input->points[first], b = input->points[last];
    DPoint u = OutlineSubtract(input->points[(first + 1) % input->count], a);
    DPoint v = OutlineSubtract(input->points[(last + 1) % input->count], b);
    double lu = hypot(u.x, u.y), lv = hypot(v.x, v.y);
    if (lu <= 0 || lv <= 0 || fabs(turn) >= M_PI - 1e-9)
        return 0;
    u = OutlinePoint(u.x / lu, u.y / lu);
    v = OutlinePoint(v.x / lv, v.y / lv);
    double cross = OutlineCross(u, v), r = turn > 0 ? radius : -radius;
    if (fabs(cross) < 1e-9 || cross * turn <= 0)
        return 0;
    DPoint gap = OutlinePoint(b.x - a.x - r * (v.y - u.y), b.y - a.y + r * (v.x - u.x));
    double t = OutlineCross(gap, v) / cross;
    join->incomingEdge = first;
    join->outgoingEdge = last;
    join->center = OutlinePoint(a.x + t * u.x - r * u.y, a.y + t * u.y + r * u.x);
    join->startAngle = atan2(-r * u.x, r * u.y);
    join->sweep = turn;
    return 1;
}

/* Signed distance between consecutive tangent points on their common edge. */
double RollingJoinGap(const LayoutOutline *input, SampledFillet a, SampledFillet b)
{
    int i = a.outgoingEdge;
    DPoint edge = OutlineSubtract(input->points[(i + 1) % input->count], input->points[i]);
    return OutlineDot(OutlineSubtract(b.center, a.center), edge) / hypot(edge.x, edge.y);
}

/* Build each monotone turn chain's offset envelope in boundary order.
   When adjacent centers run backwards, the intermediate support cannot
   touch the rolling disk. Pop it and intersect the surviving offsets.
   Never merge across an inflection or bridge the mouth of a recess. */
int RoundMixedFillet(const LayoutOutline *input, LayoutOutline *output,
                     double radius, double minStep, double step)
{
    int i, n = input->count, start = -1, count = 0, valid = 0;
    for (i = 0; i < n; i++)
        if (FilletTurnAt(input, i) > 0 && FilletTurnAt(input, (i + n - 1) % n) < 0)
        {
            start = i;
            break;
        }
    if (start < 0)
        return 0;
    SampledFillet *joins = calloc(n, sizeof(*joins));
    if (!joins)
        return 0;
    for (i = 0; i < n; i++)
    {
        int last = (start + i) % n, first = (last + n - 1) % n;
        double turn = FilletTurnAt(input, last);
        for (;;)
        {
            if (!RollingJoin(input, first, last, turn, radius, &joins[count]))
                goto cleanup;
            if (!count || joins[count - 1].sweep * turn < 0 ||
                RollingJoinGap(input, joins[count - 1], joins[count]) > 1e-7)
                break;
            count--;
            first = joins[count].incomingEdge;
            turn += joins[count].sweep;
        }
        count++;
    }
    output->count = 0;
    output->twiceArcArea = 0;
    for (i = 0; i < count; i++)
    {
        SampledFillet a = joins[i], b = joins[(i + 1) % count];
        if (RollingJoinGap(input, a, b) < -1e-7)
            goto cleanup;
        double chord = SampledArcStep(radius, step, a.sweep);
        if (OutlineArcSegments(radius, a.sweep, chord, 0) == 0)
        {
            if (!OutlineAppend(output, OutlineArcPoint(a.center, radius, a.startAngle + a.sweep / 2)))
                goto cleanup;
        }
        else if (!OutlineAppendArc(output, a.center, radius, a.startAngle, a.sweep, chord, 0, 1))
            goto cleanup;
    }
    CloseLayoutOutline(output);
    output->twiceArcArea = 0;
    ThinFilletSamples(output, step);
    valid = ValidateRoundedOutline(output, minStep, 0) &&
            RollingOrientation(input) == RollingOrientation(output) && RollingFit(output, radius, step);
cleanup:
    free(joins);
    return valid;
}

int RoundFilletContour(const LayoutOutline *source, LayoutOutline *output, double radius,
                       double minStep, double step, double *appliedRadius)
{
    LayoutOutline prepared = {0}, clean = {0};
    LayoutFillet *corners = malloc(source->count * sizeof(*corners));
    if (corners == NULL)
        return 0;
    const LayoutOutline *input = PrepareFilletContour(source, &clean) ? &clean : source;

    int valid = input == &clean && RoundMixedFillet(input, output, radius, minStep, step);
    if (!valid)
        valid = TryRoundedFillets(input, output, corners, radius, minStep, step);
    if (!valid && input == &clean)
        valid = RoundConvexFillet(input, output, radius, minStep, step);
    if (!valid && CopyFilletSamples(input, &prepared) &&
        FitFilletTransitions(&prepared, radius, SampledFilletChord(radius, step)))
        valid = RoundMixedFillet(&prepared, output, radius, minStep, step) ||
                TryRoundedFillets(&prepared, output, corners, radius, minStep, step);
    if (!valid && CopyFilletSamples(input, &prepared))
    {
        ThinFilletSamples(&prepared, minStep);
        MergeCloseFilletCorners(&prepared, radius, step);
        valid = TryRoundedFillets(&prepared, output, corners, radius, minStep, step);
    }
    if (!valid)
        valid = RoundSampledFilletCorners(input, output, radius, minStep, step) > 0;
    if (!valid && CopyFilletSamples(input, &prepared))
    {
        PreserveTessellatedFillets(&prepared, step);
        ThinFilletSamples(&prepared, minStep);
        ExtendSharpFilletSides(&prepared, step);
        valid = TryRoundedFillets(&prepared, output, corners, radius, minStep, step);
    }
    double cap;
    if (!valid && HasConcaveFilletBoundary(input) && CopyFilletSamples(input, &prepared) &&
        CapNarrowFilletTips(&prepared, radius, step, 1, &cap) && cap >= radius &&
        ValidateRoundedOutline(&prepared, minStep, 0) && RollingFit(&prepared, radius, step))
    {
        FreeLayoutOutline(output);
        *output = prepared;
        prepared.points = NULL;
        prepared.smooth = NULL;
        *appliedRadius = cap;
        valid = 1;
    }
    FreeLayoutOutline(&prepared);
    FreeLayoutOutline(&clean);
    free(corners);
    return valid;
}

#define FILLET_SOURCE_PROPERTY "LeditFilletSourceV2"
#define LEGACY_FILLET_SOURCE_PROPERTY "LeditFilletSourceV1"

typedef struct
{
    unsigned int hash;
    unsigned int count;
} FilletSourceHeader;

unsigned int FilletVertexHash(DPoint point)
{
    unsigned int x = (unsigned int)(LCoord)round(point.x);
    unsigned int y = (unsigned int)(LCoord)round(point.y);
    unsigned int value = (x * 0x9e3779b1U) ^ (y * 0x85ebca77U);
    return (value ^ (value >> 16)) * 0x7feb352dU;
}

/* L-Edit can reorder a contour or discard redundant straight-edge vertices. */
unsigned int FilletOutlineHash(const LayoutOutline *outline, int ignoreStraightVertices)
{
    unsigned int hash = 0, first = 0, previous = 0;
    int retained = 0, i;
    for (i = 0; i < outline->count; i++)
    {
        DPoint point = outline->points[i];
        if (ignoreStraightVertices)
        {
            DPoint start = outline->points[(i + outline->count - 1) % outline->count];
            DPoint end = outline->points[(i + 1) % outline->count];
            if (FilletOrientation(start, point, end) == 0 &&
                OutlineDot(OutlineSubtract(point, start), OutlineSubtract(end, point)) > 0)
                continue;
        }

        unsigned int current = FilletVertexHash(point);
        if (retained == 0)
            first = current;
        else
            hash += (previous ^ current) * (previous + current) + previous;
        previous = current;
        retained++;
    }
    if (retained > 0)
        hash += (previous ^ first) * (previous + first) + previous;
    return hash;
}

unsigned int FilletSourceSize(unsigned int count)
{
    unsigned int vertexSize = sizeof(DPoint) + sizeof(unsigned char);
    if (count < 3 || count > (UINT_MAX - sizeof(FilletSourceHeader)) / vertexSize)
        return 0;
    return sizeof(FilletSourceHeader) + count * vertexSize;
}

void SaveFilletSource(LObject object, const LayoutOutline *source, const LayoutOutline *rounded)
{
    unsigned int size = FilletSourceSize(source->count);
    unsigned char *data = size == 0 ? NULL : malloc(size);
    if (data == NULL)
        return;

    FilletSourceHeader header = {FilletOutlineHash(rounded, 1), (unsigned int)source->count};
    size_t pointBytes = source->count * sizeof(*source->points);
    memcpy(data, &header, sizeof(header));
    memcpy(data + sizeof(header), source->points, pointBytes);
    memcpy(data + sizeof(header) + pointBytes, source->smooth, source->count);
    LEntity_AssignBlobProperty((LEntity)object, FILLET_SOURCE_PROPERTY, data, size);
    free(data);
}

int ReadFilletSource(LObject object, const LayoutOutline *selected, unsigned int hash,
                     LayoutOutline *outline)
{
    const char *property = FILLET_SOURCE_PROPERTY;
    if (LEntity_PropertyExists((LEntity)object, property) != LStatusOK)
    {
        property = LEGACY_FILLET_SOURCE_PROPERTY;
        if (LEntity_PropertyExists((LEntity)object, property) != LStatusOK)
            return 0;
        hash = FilletOutlineHash(selected, 0);
    }
    unsigned int size = LEntity_GetPropertyValueSize((LEntity)object, property);
    if (size < FilletSourceSize(3))
        return 0;

    unsigned char *data = malloc(size);
    if (data == NULL)
        return 0;

    int valid = 0;
    if (LEntity_GetPropertyValue((LEntity)object, property, data, size) == LStatusOK)
    {
        FilletSourceHeader header;
        memcpy(&header, data, sizeof(header));
        if (header.hash == hash && header.count <= INT_MAX && size == FilletSourceSize(header.count))
        {
            unsigned int i;
            for (i = 0; i < header.count; i++)
            {
                DPoint point;
                memcpy(&point, data + sizeof(header) + i * sizeof(point), sizeof(point));
                if (!isfinite(point.x) || !isfinite(point.y) ||
                    fabs(point.x) > WORLD_MAX || fabs(point.y) > WORLD_MAX ||
                    !OutlineAppend(outline, point))
                    break;
                outline->smooth[outline->count - 1] =
                    data[sizeof(header) + header.count * sizeof(point) + i] != 0;
            }
            valid = i == header.count && outline->count == (int)header.count && OutlineArea(outline) > 0;
        }
    }
    free(data);
    return valid;
}

double FilletEdgeLength(const LayoutOutline *outline, int edge)
{
    return OutlineDistance(outline->points[edge], outline->points[(edge + 1) % outline->count]);
}

/* Recover a legacy circular fillet from its sampled arc and both tangent edges. */
int InferFilletCorner(const LayoutOutline *outline, int left, int right, int chords,
                      double tolerance, DPoint *vertex)
{
    if (chords < 3)
        return 0;

    int count = outline->count;
    DPoint a = outline->points[(left + 1) % count], b = outline->points[right];
    DPoint incoming = OutlineSubtract(a, outline->points[left]);
    DPoint outgoing = OutlineSubtract(outline->points[(right + 1) % count], b);
    double cross = OutlineCross(incoming, outgoing);
    double turn = atan2(cross, OutlineDot(incoming, outgoing));
    if (fabs(turn) < M_PI / 12 || fabs(turn) >= 0.95 * M_PI)
        return 0;

    DPoint gap = OutlineSubtract(b, a);
    double alongIncoming = OutlineCross(gap, outgoing) / cross;
    double alongOutgoing = OutlineCross(gap, incoming) / cross;
    double length = hypot(incoming.x, incoming.y);
    double firstTrim = alongIncoming * length;
    double lastTrim = -alongOutgoing * hypot(outgoing.x, outgoing.y);
    double radius = (firstTrim + lastTrim) / (2 * tan(fabs(turn) / 2));
    if (firstTrim <= 0 || lastTrim <= 0 || fabs(firstTrim - lastTrim) > tolerance ||
        radius <= tolerance)
        return 0;

    double signedRadius = turn > 0 ? radius : -radius;
    DPoint center = OutlinePoint(a.x - incoming.y * signedRadius / length,
                                 a.y + incoming.x * signedRadius / length);
    int i = (left + 1) % count;
    for (;; i = (i + 1) % count)
    {
        /* Chord length is not a measure of coordinate uncertainty. A
           real bump must not be swallowed by an inferred legacy arc. */
        if (fabs(OutlineDistance(outline->points[i], center) - radius) > fmin(tolerance, 2.0))
            return 0;
        if (i == right)
            break;
        DPoint radial = OutlineSubtract(outline->points[i], center);
        DPoint next = OutlineSubtract(outline->points[(i + 1) % count], center);
        if (OutlineCross(radial, next) * signedRadius <= 0)
            return 0;
    }

    *vertex = OutlinePoint(a.x + alongIncoming * incoming.x, a.y + alongIncoming * incoming.y);
    return fabs(vertex->x) <= WORLD_MAX && fabs(vertex->y) <= WORLD_MAX;
}

int InferLegacyFilletSource(const LayoutOutline *outline, LayoutOutline *source, double step)
{
    int count = outline->count;
    double shortest = HUGE_VAL;
    int i;
    for (i = 0; i < count; i++)
    {
        if (fabs(FilletTurnAt(outline, i)) > ROUNDED_MAX_TURN)
            return 0;
        shortest = fmin(shortest, FilletEdgeLength(outline, i));
    }

    double longEdge = 3 * fmax(shortest, step);
    int start = 0;
    while (start < count && FilletEdgeLength(outline, start) < longEdge)
        start++;
    if (start == count)
        return 0;

    int edge = start, remaining = count, inferred = 0;
    while (remaining > 0)
    {
        int right = (edge + 1) % count, chords = 0;
        while (right != start && FilletEdgeLength(outline, right) < longEdge)
        {
            right = (right + 1) % count;
            chords++;
        }

        DPoint vertex;
        if (right != edge && InferFilletCorner(outline, edge, right, chords, 4 + shortest, &vertex))
        {
            if (!OutlineAppend(source, vertex))
                return 0;
            inferred++;
        }
        else
        {
            i = (edge + 1) % count;
            for (;; i = (i + 1) % count)
            {
                if (!OutlineAppend(source, outline->points[i]))
                    return 0;
                source->smooth[source->count - 1] = outline->smooth[i];
                if (i == right)
                    break;
            }
        }
        remaining -= chords + 1;
        edge = right;
    }

    CloseLayoutOutline(source);
    return inferred > 0 && source->count >= 3 && RoundedOutlineIsSimple(source);
}

typedef enum
{
    RoundCreated,
    RoundUnreadable,
    RoundUnfit,
    RoundWriteFailed,
    RoundSameGeometry,
    RoundResultCount
} RoundedPolygonResult;

/* Both geometry creation and the read-only coordinate dump must resolve
   the same stored/legacy contour, including the legacy retry on raw input. */
static LayoutOutline *ResolveFilletInput(LObject source, LayoutOutline *input,
                                         LayoutOutline *recovered, unsigned int hash,
                                         double step, int *inferred)
{
    *inferred = 0;
    if (ReadFilletSource(source, input, hash, recovered))
        return recovered;
    recovered->count = 0;
    *inferred = InferLegacyFilletSource(input, recovered, step);
    return *inferred ? recovered : input;
}

RoundedPolygonResult CreateRoundedPolygonStepped(LCell cell, LLayer layer, LObject source,
                                                 const double *radii, int tierCount, double minStep,
                                                 LObject *createdObject, double *usedRadius,
                                                 int *usedTier, double *appliedRadius)
{
    *createdObject = NULL;
    if (usedRadius != NULL)
        *usedRadius = 0;
    if (usedTier != NULL)
        *usedTier = 0;
    *appliedRadius = 0;
    LayoutOutline input = {0};
    LayoutOutline output = {0};
    LayoutOutline sourceContour = {0};
    RoundedPolygonResult result = RoundUnreadable;
    LShapeType shape = LObject_GetShape(source);
    int circle = shape == LCircle;
    double step = minStep + sqrt(2.0); /* Grid rounding can shorten a chord by up to sqrt(2). */
    int readable = ReadShapeOutline(cell, layer, source, &input, step, 0, 8 * step);
    CloseLayoutOutline(&input);

    if (readable && input.count >= 3 && OutlineArea(&input) > 0)
    {
        result = RoundUnfit;
        int valid = 0;
        int inferred = 0;
        int plainPolygon = shape == LPolygon && !LPolygon_HasCurve(source);
        unsigned int inputHash = plainPolygon ? FilletOutlineHash(&input, 1) : 0;
        const LayoutOutline *rounded = &output;
        LayoutOutline *base = &input;
        LayoutOutline *chosenBase = base;
        int tier;
        if (plainPolygon)
            base = ResolveFilletInput(source, &input, &sourceContour, inputHash, step, &inferred);

        for (tier = 0; tier < tierCount; tier++)
        {
            double radius = radii[tier];
            double tierApplied = 0;
            LayoutOutline *attemptBase = base;
            output.count = 0;
            output.twiceArcArea = 0;
            if (circle)
            {
                rounded = &input;
                /* The source circle has constant curvature; avoid a quadratic
                   scan over its uniformly spaced chords. */
                valid = radius > 0 && LCircle_GetRadius(source) >= radius &&
                        ValidateRoundedOutline(&input, minStep, 1);
            }
            else
            {
                rounded = &output;
                tierApplied = RoundCircularCrescent(attemptBase, &output, radius, minStep, step);
                valid = tierApplied >= radius && RollingFit(&output, radius, step);
                if (!valid)
                {
                    tierApplied = 0;
                    output.count = 0;
                    output.twiceArcArea = 0;
                    valid = RoundFilletContour(attemptBase, &output, radius, minStep, step, &tierApplied);
                    if (!valid && inferred)
                    {
                        attemptBase = &input;
                        tierApplied = 0;
                        output.count = 0;
                        output.twiceArcArea = 0;
                        valid = RoundFilletContour(attemptBase, &output, radius, minStep, step, &tierApplied);
                    }
                }
            }

            if (valid)
            {
                chosenBase = attemptBase;
                *appliedRadius = tierApplied;
                if (usedRadius != NULL)
                    *usedRadius = radius;
                if (usedTier != NULL)
                    *usedTier = tier;
                break;
            }
        }

        if (valid && plainPolygon && inputHash == FilletOutlineHash(rounded, 1) &&
            LObject_GetLayer(cell, source) == layer)
            result = RoundSameGeometry;
        else if (valid)
        {
            *createdObject = WriteRoundedOutline(cell, layer, rounded);
            result = *createdObject != NULL ? RoundCreated : RoundWriteFailed;
            if (*createdObject != NULL && !circle)
                SaveFilletSource(*createdObject, chosenBase, rounded);
        }
    }
    FreeLayoutOutline(&sourceContour);
    FreeLayoutOutline(&output);
    FreeLayoutOutline(&input);
    return result;
}

RoundedPolygonResult CreateRoundedPolygon(LCell cell, LLayer layer, LObject source,
                                          double radius, double minStep,
                                          LObject *createdObject, double *appliedRadius)
{
    return CreateRoundedPolygonStepped(cell, layer, source, &radius, 1, minStep,
                                       createdObject, NULL, NULL, appliedRadius);
}

#define ROUND_DEFAULT_TIERS 5
#define ROUND_MAX_TIERS 100

static int RoundIsBlankText(const char *s)
{
    if (!s)
        return 1;
    while (*s)
    {
        if (*s != ' ' && *s != '\t' && *s != '\r' && *s != '\n')
            return 0;
        s++;
    }
    return 1;
}

static int RoundParsePositiveDouble(const char *text, double maxValue, double *out)
{
    char *end = NULL;
    double v;
    if (!text)
        return 0;
    while (*text == ' ' || *text == '\t')
        text++;
    if (*text == '\0')
        return 0;
    v = strtod(text, &end);
    if (end == text)
        return 0;
    while (*end == ' ' || *end == '\t')
        end++;
    if (*end != '\0' || !isfinite(v) || v <= 0 || v > maxValue)
        return 0;
    *out = v;
    return 1;
}

static int RoundParseTierCount(const char *text, int *outTiers)
{
    char *end = NULL;
    long v;
    if (RoundIsBlankText(text))
    {
        *outTiers = ROUND_DEFAULT_TIERS;
        return 1;
    }
    while (*text == ' ' || *text == '\t')
        text++;
    v = strtol(text, &end, 10);
    if (end == text)
        return 0;
    while (*end == ' ' || *end == '\t')
        end++;
    if (*end != '\0' || v < 1 || v > ROUND_MAX_TIERS)
        return 0;
    *outTiers = (int)v;
    return 1;
}

static int BuildFilletRadiusTiers(double targetDbu, int hasMin, double minDbu, int tiers,
                                  double *outRadii, int maxOut)
{
    int count = 0, i;
    if (targetDbu <= 0 || maxOut <= 0)
        return 0;
    if (!hasMin || tiers <= 1 || fabs(targetDbu - minDbu) < 1e-9)
    {
        outRadii[0] = targetDbu;
        return 1;
    }
    if (tiers > maxOut)
        tiers = maxOut;
    for (i = 0; i < tiers; i++)
    {
        double r = (i == tiers - 1) ? minDbu : targetDbu - (targetDbu - minDbu) * (double)i / (double)(tiers - 1);
        if (r <= 0)
            continue;
        if (count > 0 && fabs(r - outRadii[count - 1]) < 1e-9)
            continue;
        outRadii[count++] = r;
    }
    return count;
}

double RoundedMinimumPointSpacing(LFile file)
{
    return 0.01 / LFile_IntUtoMicrons(file, 1);
}

void RoundSelectedCorners(void)
{
    LCell cell = LCell_GetVisible();
    LSelection selection = LSelection_GetList();
    if (cell == NULL || selection == NULL)
    {
        LDialog_AlertBox("Select shapes to round.");
        return;
    }

    LDialogItem input[3] = {
        {"Target radius (um, required)", "0.5"},
        {"Min radius (um, optional)", ""},
        {"Fallback tiers (default 5)", "5"}
    };
    if (!LDialog_MultiLineInputBox("Round corners - target or stepped fallback (10 nm)", input, 3))
        return;

    LFile file = LCell_GetFile(cell);
    double maxMicrons = LFile_IntUtoMicrons(file, WORLD_MAX);
    double targetMicrons = 0, minMicrons = 0;
    int hasMin = !RoundIsBlankText(input[1].value);
    int tiers = ROUND_DEFAULT_TIERS;
    if (!RoundParsePositiveDouble(input[0].value, maxMicrons, &targetMicrons))
    {
        LDialog_AlertBox("Enter a positive target corner radius within the design coordinate range.");
        return;
    }
    if (hasMin && (!RoundParsePositiveDouble(input[1].value, maxMicrons, &minMicrons) ||
                   minMicrons > targetMicrons))
    {
        LDialog_AlertBox("Enter a positive minimum radius no larger than the target radius, or leave it blank.");
        return;
    }
    if (!RoundParseTierCount(input[2].value, &tiers))
    {
        LDialog_AlertBox("Enter an integer fallback tier count between 1 and 100, or leave it blank for 5.");
        return;
    }
    if (hasMin && minMicrons < targetMicrons && tiers < 2)
    {
        LDialog_AlertBox("Enter at least 2 fallback tiers when minimum radius is smaller than target radius.");
        return;
    }

    OutputLayerChoice output;
    if (!ChooseOutputLayer(cell, 1, &output))
        return;

    double targetDbu = LFile_MicronsToIntU(file, targetMicrons);
    double minDbu = hasMin ? LFile_MicronsToIntU(file, minMicrons) : targetDbu;
    double minStep = RoundedMinimumPointSpacing(file);
    if (targetDbu <= 0 || minDbu <= 0)
    {
        LDialog_AlertBox("Corner radius is below the design grid resolution.");
        return;
    }
    double radii[ROUND_MAX_TIERS];
    int tierCount = BuildFilletRadiusTiers(targetDbu, hasMin, minDbu, tiers, radii, ROUND_MAX_TIERS);
    if (tierCount <= 0)
    {
        LDialog_AlertBox("Could not build valid corner radius tiers.");
        return;
    }

    int selectionCount = 0;
    LSelection item;
    for (item = selection; item != NULL; item = LSelection_GetNext(item))
        selectionCount++;
    LObject *objects = malloc(selectionCount * sizeof(*objects));
    if (objects == NULL)
    {
        LDialog_AlertBox("Could not allocate the list of rounded polygons.");
        return;
    }

    /* Creating layout objects can change the live selection. Snapshot the inputs first. */
    int i = 0;
    for (item = selection; item != NULL; item = LSelection_GetNext(item))
        objects[i++] = LSelection_GetObject(item);

    int counts[RoundResultCount] = {0};
    int crescentCount = 0;
    int fallbackCount = 0;
    double minCrescentRadius = HUGE_VAL, maxCrescentRadius = 0;
    double minUsedRadius = HUGE_VAL, maxUsedRadius = 0;
    for (i = 0; i < selectionCount; i++)
    {
        LObject object = objects[i];
        if (object == NULL)
        {
            counts[RoundUnreadable]++;
            continue;
        }

        LLayer layer = ResolveObjectOutputLayer(cell, &output, object);
        if (layer == NULL)
            continue;
        double applied = 0, usedRadius = 0;
        int usedTier = 0;
        LObject created = NULL;
        RoundedPolygonResult result = CreateRoundedPolygonStepped(cell, layer, object, radii, tierCount,
                                                                  minStep, &created, &usedRadius,
                                                                  &usedTier, &applied);
        if (created != NULL)
            objects[counts[RoundCreated]] = created;
        counts[result]++;
        if (result == RoundCreated || result == RoundSameGeometry)
        {
            if (usedRadius > 0)
            {
                minUsedRadius = fmin(minUsedRadius, usedRadius);
                maxUsedRadius = fmax(maxUsedRadius, usedRadius);
            }
            if (usedTier > 0)
                fallbackCount++;
            if (applied > 0)
            {
                crescentCount++;
                minCrescentRadius = fmin(minCrescentRadius, applied);
                maxCrescentRadius = fmax(maxCrescentRadius, applied);
            }
        }
    }

    int selectedResults = 0;
    if (counts[RoundCreated] > 0)
    {
        LSelection_DeselectAll();
        for (i = 0; i < counts[RoundCreated]; i++)
        {
            if (LSelection_AddObject(objects[i]) == LStatusOK)
                selectedResults++;
        }
    }
    free(objects);
    LDisplay_Refresh();
    ReportSkippedOutputLayers(&output);

    double unit = LFile_IntUtoMicrons(file, 1);
    char fallbackReport[180] = "";
    if (fallbackCount > 0 && minUsedRadius <= maxUsedRadius)
    {
        if (maxUsedRadius == minUsedRadius)
            snprintf(fallbackReport, sizeof(fallbackReport),
                     "\nFallback radius (um): target %.6g -> applied %.6g (%d shape(s), %d tiers)",
                     targetMicrons, maxUsedRadius * unit, fallbackCount, tierCount);
        else
            snprintf(fallbackReport, sizeof(fallbackReport),
                     "\nFallback radius (um): target %.6g -> applied %.6g to %.6g (%d fallback, %d tiers)",
                     targetMicrons, minUsedRadius * unit, maxUsedRadius * unit, fallbackCount, tierCount);
    }

    char crescentReport[160] = "";
    if (crescentCount > 0)
    {
        if (crescentCount == 1 || maxCrescentRadius == minCrescentRadius)
            snprintf(crescentReport, sizeof(crescentReport),
                     "\nTip radius (um): requested %.6g, applied %.6g",
                     targetMicrons, maxCrescentRadius * unit);
        else
            snprintf(crescentReport, sizeof(crescentReport),
                     "\nTip radius (um): requested %.6g, applied %.6g to %.6g",
                     targetMicrons, minCrescentRadius * unit, maxCrescentRadius * unit);
    }

    if (fallbackCount || crescentCount || counts[RoundUnreadable] || counts[RoundUnfit] ||
        counts[RoundWriteFailed] || counts[RoundSameGeometry] || selectedResults < counts[RoundCreated])
    {
        char unfitLine[120];
        char message[640];
        if (tierCount > 1)
            snprintf(unfitLine, sizeof(unfitLine),
                     "Cannot fit radius (%.6g..%.6g um) at 10 nm spacing: %d",
                     minMicrons, targetMicrons, counts[RoundUnfit]);
        else
            snprintf(unfitLine, sizeof(unfitLine),
                     "Cannot fit requested radius at 10 nm spacing: %d",
                     counts[RoundUnfit]);
        snprintf(message, sizeof(message),
                 "Rounded polygons created: %d (selected: %d)\n"
                 "Unsupported or unreadable outlines: %d\n"
                 "%s\n"
                 "L-Edit could not write polygon: %d\n"
                 "Geometry unchanged at requested radius: %d%s%s",
                 counts[RoundCreated], selectedResults, counts[RoundUnreadable], unfitLine,
                 counts[RoundWriteFailed], counts[RoundSameGeometry], fallbackReport, crescentReport);
        LDialog_AlertBox(message);
    }
}

#endif
