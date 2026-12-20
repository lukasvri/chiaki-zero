// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// [qp] diagnostics: reads the slice QP and frame type from the first slice header of each
// access unit (H.264 and HEVC), to see whether the console encoder raises QP in busy scenes
// (bit-starved) or sits at a fixed quality floor. Self-contained (no chiaki dependencies)
// so it can be tested offline against encoded files.

#ifndef CHIAKI_QPDIAG_H
#define CHIAKI_QPDIAG_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
	QPDIAG_SLICE_P = 0,
	QPDIAG_SLICE_B = 1,
	QPDIAG_SLICE_I = 2
} QpDiagSliceType;

typedef struct qpdiag_frame_t
{
	int qp; // SliceQpY of the first slice (26 + init_qp_minus26 + slice_qp_delta)
	QpDiagSliceType slice_type;
	bool idr; // IDR NAL unit type
	int bit_depth; // luma bit depth of the active SPS
	bool cu_qp_delta; // QP can also change per block (HEVC cu_qp_delta_enabled_flag; always for H.264)
} QpDiagFrame;

typedef enum
{
	QPDIAG_FAIL = -1, // a slice was found but could not be parsed (or its parameter sets are missing)
	QPDIAG_NO_SLICE = 0, // only non-VCL NAL units (e.g. a header with VPS/SPS/PPS); parameter sets are stored
	QPDIAG_OK = 1
} QpDiagResult;

typedef struct qpdiag_t QpDiag;

QpDiag *qpdiag_new(bool hevc);
void qpdiag_free(QpDiag *qd);

/**
 * Parse an Annex B access unit (or a header holding parameter sets). Parameter sets found before
 * the first slice are stored. Never reads outside [data, data + size).
 */
QpDiagResult qpdiag_parse(QpDiag *qd, const uint8_t *data, size_t size, QpDiagFrame *out);

/**
 * Parse and add one access unit (size = its byte size) to the current window. Frames that fail to
 * parse are only counted (fail=N in the report).
 */
void qpdiag_account(QpDiag *qd, const uint8_t *data, size_t size);

/**
 * Format the window as "frames=N qp_avg=... codec=..." (without the "[qp]" prefix) and reset it.
 * Returns false if the window has no frames.
 */
bool qpdiag_report(QpDiag *qd, char *buf, size_t buf_size);

#ifdef __cplusplus
}
#endif

#endif // CHIAKI_QPDIAG_H
