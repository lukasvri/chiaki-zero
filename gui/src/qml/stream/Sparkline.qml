import QtQuick

import "../ui"

// Small line chart of the last samples (oldest first). Optional dashed reference line (e.g. the
// requested bitrate). The scale is 0..max(values, reference, minimumMax).
Canvas {
    id: spark

    property var values: []
    property real reference: -1          // < 0: no reference line
    property real minimumMax: 1
    property int capacity: 60
    property color color: Theme.accent
    property color referenceColor: Theme.textSubtle
    property bool fill: true

    implicitWidth: 200 * Theme.s
    implicitHeight: 40 * Theme.s
    renderStrategy: Canvas.Cooperative

    readonly property real maxValue: {
        let m = Math.max(minimumMax, reference);
        const v = values || [];
        for (let i = 0; i < v.length; ++i) {
            if (isFinite(v[i]) && v[i] > m)
                m = v[i];
        }
        return m * 1.1;
    }

    onValuesChanged: requestPaint()
    onReferenceChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()
    onVisibleChanged: if (visible) requestPaint()

    onPaint: {
        const ctx = getContext("2d");
        ctx.reset();
        const w = width, h = height;
        if (w <= 0 || h <= 0)
            return;
        // baseline
        ctx.strokeStyle = Qt.rgba(1, 1, 1, 0.08);
        ctx.lineWidth = 1;
        ctx.beginPath();
        ctx.moveTo(0, h - 0.5);
        ctx.lineTo(w, h - 0.5);
        ctx.stroke();

        const v = values || [];
        const n = v.length;
        const step = capacity > 1 ? w / (capacity - 1) : w;
        const x0 = w - (n - 1) * step;
        const yOf = (val) => h - 1 - Math.max(0, Math.min(1, (isFinite(val) ? val : 0) / maxValue)) * (h - 3);

        if (reference >= 0) {
            ctx.strokeStyle = referenceColor;
            ctx.lineWidth = 1;
            const yr = Math.round(yOf(reference)) + 0.5;
            for (let x = 0; x < w; x += 8) {
                ctx.beginPath();
                ctx.moveTo(x, yr);
                ctx.lineTo(Math.min(w, x + 4), yr);
                ctx.stroke();
            }
        }
        if (n < 2)
            return;
        ctx.beginPath();
        ctx.moveTo(x0, yOf(v[0]));
        for (let i = 1; i < n; ++i)
            ctx.lineTo(x0 + i * step, yOf(v[i]));
        if (fill) {
            ctx.save();
            ctx.lineTo(x0 + (n - 1) * step, h);
            ctx.lineTo(x0, h);
            ctx.closePath();
            ctx.fillStyle = Qt.rgba(spark.color.r, spark.color.g, spark.color.b, 0.18);
            ctx.fill();
            ctx.restore();
            ctx.beginPath();
            ctx.moveTo(x0, yOf(v[0]));
            for (let j = 1; j < n; ++j)
                ctx.lineTo(x0 + j * step, yOf(v[j]));
        }
        ctx.strokeStyle = spark.color;
        ctx.lineWidth = 1.5;
        ctx.stroke();
    }
}
