// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "qpdiag.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Slice headers are short: QP comes well within the first bytes even with explicit RPS and
// weighted prediction tables. Parameter sets are small too.
#define QPDIAG_SLICE_RBSP_MAX 1024
#define QPDIAG_PS_RBSP_MAX 4096
#define QPDIAG_MAX_NALS 64
#define QPDIAG_WINDOW_MAX 1024

// ---------------------------------------------------------------------------------------------
// bit reader with bounds checks: reading past the end sets err and returns 0

typedef struct
{
	const uint8_t *buf;
	size_t size_bits;
	size_t pos;
	bool err;
} BitReader;

static void br_init(BitReader *br, const uint8_t *buf, size_t size)
{
	br->buf = buf;
	br->size_bits = size * 8;
	br->pos = 0;
	br->err = false;
}

static uint32_t br_u(BitReader *br, unsigned n)
{
	if(n == 0)
		return 0;
	if(n > 32 || br->size_bits - br->pos < n || br->pos > br->size_bits)
	{
		br->err = true;
		br->pos = br->size_bits;
		return 0;
	}
	uint32_t v = 0;
	for(unsigned i = 0; i < n; i++)
	{
		v = (v << 1) | ((br->buf[br->pos >> 3] >> (7 - (br->pos & 7))) & 1);
		br->pos++;
	}
	return v;
}

static void br_skip(BitReader *br, unsigned n)
{
	while(n > 32)
	{
		br_u(br, 32);
		n -= 32;
	}
	br_u(br, n);
}

static uint32_t br_ue(BitReader *br)
{
	unsigned lz = 0;
	while(!br->err && br_u(br, 1) == 0)
	{
		if(++lz > 31)
		{
			br->err = true;
			return 0;
		}
	}
	if(br->err)
		return 0;
	if(lz == 0)
		return 0;
	return (uint32_t)(((uint64_t)1 << lz) - 1 + br_u(br, lz));
}

static int32_t br_se(BitReader *br)
{
	uint32_t k = br_ue(br);
	if(k & 1)
		return (int32_t)((k >> 1) + 1);
	return -(int32_t)(k >> 1);
}

static unsigned ceil_log2(uint32_t x)
{
	unsigned n = 0;
	while(n < 32 && ((uint64_t)1 << n) < x)
		n++;
	return n;
}

// copy a NAL unit (starting at its header) without emulation prevention bytes; stops at the next start code
static size_t nal_unescape(const uint8_t *src, size_t src_len, uint8_t *dst, size_t dst_max)
{
	size_t n = 0;
	unsigned zeros = 0;
	for(size_t i = 0; i < src_len && n < dst_max; i++)
	{
		uint8_t c = src[i];
		if(zeros >= 2)
		{
			if(c == 3)
			{
				zeros = 0;
				continue;
			}
			if(c <= 2)
				break; // 00 00 00 / 00 00 01: next start code (or trailing zeros)
		}
		zeros = c == 0 ? zeros + 1 : 0;
		dst[n++] = c;
	}
	return n;
}

// returns the position right after the next 00 00 01 at or after p, or NULL
static const uint8_t *find_start_code(const uint8_t *p, const uint8_t *end)
{
	while(end - p >= 3)
	{
		if(p[2] > 1)
			p += 3;
		else if(p[0] == 0 && p[1] == 0 && p[2] == 1)
			return p + 3;
		else
			p++;
	}
	return NULL;
}

// ---------------------------------------------------------------------------------------------
// parameter sets

#define HEVC_MAX_SPS 16
#define HEVC_MAX_PPS 64
#define HEVC_MAX_ST_RPS 64
#define HEVC_MAX_LT_SPS 32
#define H264_MAX_SPS 32
#define H264_MAX_PPS 256

typedef struct
{
	uint8_t num_negative, num_positive;
	int32_t delta_s0[16], delta_s1[16];
	uint8_t used_s0[16], used_s1[16];
} StRps;

typedef struct
{
	bool valid;
	unsigned chroma_array_type;
	bool separate_colour_plane;
	unsigned bit_depth;
	unsigned log2_max_poc_lsb;
	uint32_t pic_size_in_ctbs;
	bool sao_enabled;
	unsigned num_st_rps;
	StRps st_rps[HEVC_MAX_ST_RPS + 1]; // + 1: slice-level set
	bool long_term_present;
	unsigned num_lt_sps;
	uint8_t lt_used_sps[HEVC_MAX_LT_SPS];
	bool temporal_mvp_enabled;
} HevcSps;

typedef struct
{
	bool valid;
	unsigned sps_id;
	bool dependent_slice_segments_enabled;
	bool output_flag_present;
	unsigned num_extra_slice_header_bits;
	bool cabac_init_present;
	unsigned num_ref_idx_l0_default_minus1, num_ref_idx_l1_default_minus1;
	int init_qp_minus26;
	bool weighted_pred, weighted_bipred;
	bool lists_modification_present;
	bool cu_qp_delta_enabled;
} HevcPps;

typedef struct
{
	bool valid;
	unsigned chroma_array_type;
	bool separate_colour_plane;
	unsigned bit_depth;
	unsigned log2_max_frame_num;
	unsigned poc_type;
	unsigned log2_max_poc_lsb;
	bool delta_pic_order_always_zero;
	bool frame_mbs_only;
} H264Sps;

typedef struct
{
	bool valid;
	unsigned sps_id;
	bool entropy_coding_mode;
	bool bottom_field_pic_order_in_frame_present;
	unsigned num_ref_idx_l0_default_minus1, num_ref_idx_l1_default_minus1;
	bool weighted_pred;
	unsigned weighted_bipred_idc;
	int pic_init_qp_minus26;
	bool redundant_pic_cnt_present;
} H264Pps;

struct qpdiag_t
{
	bool hevc;
	HevcSps hevc_sps[HEVC_MAX_SPS];
	HevcPps hevc_pps[HEVC_MAX_PPS];
	HevcSps hevc_sps_tmp; // SPS being parsed / slice-level RPS scratch
	H264Sps h264_sps[H264_MAX_SPS];
	H264Pps h264_pps[H264_MAX_PPS];
	uint8_t rbsp[QPDIAG_PS_RBSP_MAX];

	// window stats
	int qp[QPDIAG_WINDOW_MAX];
	uint32_t bytes[QPDIAG_WINDOW_MAX];
	int n;
	int frames, fails, idr, intra, no_slice;
	int bit_depth;
	bool cu_qp_delta;
};

// ---------------------------------------------------------------------------------------------
// HEVC

static void hevc_skip_profile_tier_level(BitReader *br, unsigned max_sub_layers_minus1)
{
	br_skip(br, 2 + 1 + 5 + 32 + 4 + 43 + 1); // general profile
	br_skip(br, 8); // general_level_idc
	uint8_t profile_present[8] = { 0 }, level_present[8] = { 0 };
	for(unsigned i = 0; i < max_sub_layers_minus1; i++)
	{
		profile_present[i] = br_u(br, 1);
		level_present[i] = br_u(br, 1);
	}
	if(max_sub_layers_minus1 > 0)
		for(unsigned i = max_sub_layers_minus1; i < 8; i++)
			br_skip(br, 2);
	for(unsigned i = 0; i < max_sub_layers_minus1; i++)
	{
		if(profile_present[i])
			br_skip(br, 88);
		if(level_present[i])
			br_skip(br, 8);
	}
}

static void hevc_skip_scaling_list_data(BitReader *br)
{
	for(unsigned size_id = 0; size_id < 4 && !br->err; size_id++)
	{
		for(unsigned matrix_id = 0; matrix_id < 6; matrix_id += size_id == 3 ? 3 : 1)
		{
			if(!br_u(br, 1)) // scaling_list_pred_mode_flag
				br_ue(br); // scaling_list_pred_matrix_id_delta
			else
			{
				unsigned coef_num = 1u << (4 + (size_id << 1));
				if(coef_num > 64)
					coef_num = 64;
				if(size_id > 1)
					br_se(br); // scaling_list_dc_coef_minus8
				for(unsigned i = 0; i < coef_num && !br->err; i++)
					br_se(br); // scaling_list_delta_coef
			}
		}
	}
}

// st_ref_pic_set(idx), H.265 7.3.7 / 7.4.8
static bool hevc_parse_st_rps(BitReader *br, HevcSps *sps, unsigned idx, unsigned num_sets)
{
	StRps *rps = &sps->st_rps[idx];
	memset(rps, 0, sizeof(*rps));
	bool inter = false;
	if(idx != 0)
		inter = br_u(br, 1);
	if(inter)
	{
		unsigned delta_idx_minus1 = 0;
		if(idx == num_sets)
			delta_idx_minus1 = br_ue(br);
		if(delta_idx_minus1 + 1 > idx)
			return false;
		const StRps *ref = &sps->st_rps[idx - (delta_idx_minus1 + 1)];
		unsigned sign = br_u(br, 1);
		uint32_t abs_minus1 = br_ue(br);
		if(abs_minus1 >= 32768)
			return false;
		int32_t delta_rps = (1 - 2 * (int32_t)sign) * (int32_t)(abs_minus1 + 1);
		unsigned num_delta_pocs = ref->num_negative + ref->num_positive;
		uint8_t used[33], use_delta[33];
		for(unsigned j = 0; j <= num_delta_pocs; j++)
		{
			used[j] = br_u(br, 1);
			use_delta[j] = 1;
			if(!used[j])
				use_delta[j] = br_u(br, 1);
		}
		if(br->err)
			return false;
		// (7-61)
		unsigned i = 0;
		for(int j = (int)ref->num_positive - 1; j >= 0; j--)
		{
			int32_t d = ref->delta_s1[j] + delta_rps;
			if(d < 0 && use_delta[ref->num_negative + j])
			{
				if(i >= 16) return false;
				rps->delta_s0[i] = d;
				rps->used_s0[i++] = used[ref->num_negative + j];
			}
		}
		if(delta_rps < 0 && use_delta[num_delta_pocs])
		{
			if(i >= 16) return false;
			rps->delta_s0[i] = delta_rps;
			rps->used_s0[i++] = used[num_delta_pocs];
		}
		for(unsigned j = 0; j < ref->num_negative; j++)
		{
			int32_t d = ref->delta_s0[j] + delta_rps;
			if(d < 0 && use_delta[j])
			{
				if(i >= 16) return false;
				rps->delta_s0[i] = d;
				rps->used_s0[i++] = used[j];
			}
		}
		rps->num_negative = (uint8_t)i;
		// (7-62)
		i = 0;
		for(int j = (int)ref->num_negative - 1; j >= 0; j--)
		{
			int32_t d = ref->delta_s0[j] + delta_rps;
			if(d > 0 && use_delta[j])
			{
				if(i >= 16) return false;
				rps->delta_s1[i] = d;
				rps->used_s1[i++] = used[j];
			}
		}
		if(delta_rps > 0 && use_delta[num_delta_pocs])
		{
			if(i >= 16) return false;
			rps->delta_s1[i] = delta_rps;
			rps->used_s1[i++] = used[num_delta_pocs];
		}
		for(unsigned j = 0; j < ref->num_positive; j++)
		{
			int32_t d = ref->delta_s1[j] + delta_rps;
			if(d > 0 && use_delta[ref->num_negative + j])
			{
				if(i >= 16) return false;
				rps->delta_s1[i] = d;
				rps->used_s1[i++] = used[ref->num_negative + j];
			}
		}
		rps->num_positive = (uint8_t)i;
	}
	else
	{
		uint32_t num_negative = br_ue(br);
		uint32_t num_positive = br_ue(br);
		if(num_negative > 16 || num_positive > 16 || num_negative + num_positive > 32)
			return false;
		rps->num_negative = (uint8_t)num_negative;
		rps->num_positive = (uint8_t)num_positive;
		int32_t poc = 0;
		for(unsigned i = 0; i < num_negative; i++)
		{
			uint32_t d = br_ue(br);
			if(d >= 32768)
				return false;
			poc -= (int32_t)d + 1;
			rps->delta_s0[i] = poc;
			rps->used_s0[i] = br_u(br, 1);
		}
		poc = 0;
		for(unsigned i = 0; i < num_positive; i++)
		{
			uint32_t d = br_ue(br);
			if(d >= 32768)
				return false;
			poc += (int32_t)d + 1;
			rps->delta_s1[i] = poc;
			rps->used_s1[i] = br_u(br, 1);
		}
	}
	return !br->err;
}

static bool hevc_parse_sps(QpDiag *qd, const uint8_t *rbsp, size_t size)
{
	BitReader br;
	br_init(&br, rbsp, size);
	br_skip(&br, 16); // NAL header
	br_skip(&br, 4); // sps_video_parameter_set_id
	unsigned max_sub_layers_minus1 = br_u(&br, 3);
	br_skip(&br, 1); // sps_temporal_id_nesting_flag
	if(max_sub_layers_minus1 > 6)
		return false;
	hevc_skip_profile_tier_level(&br, max_sub_layers_minus1);
	uint32_t sps_id = br_ue(&br);
	if(br.err || sps_id >= HEVC_MAX_SPS)
		return false;

	// parse into a temporary, so that a broken SPS does not replace a good one
	HevcSps *sps = &qd->hevc_sps_tmp;
	memset(sps, 0, sizeof(*sps));
	uint32_t chroma_format_idc = br_ue(&br);
	if(chroma_format_idc > 3)
		return false;
	if(chroma_format_idc == 3)
		sps->separate_colour_plane = br_u(&br, 1);
	sps->chroma_array_type = sps->separate_colour_plane ? 0 : chroma_format_idc;
	uint32_t width = br_ue(&br);
	uint32_t height = br_ue(&br);
	if(br_u(&br, 1)) // conformance_window_flag
	{
		br_ue(&br); br_ue(&br); br_ue(&br); br_ue(&br);
	}
	uint32_t bit_depth_luma_minus8 = br_ue(&br);
	br_ue(&br); // bit_depth_chroma_minus8
	if(bit_depth_luma_minus8 > 8)
		return false;
	sps->bit_depth = 8 + bit_depth_luma_minus8;
	uint32_t log2_max_poc_lsb_minus4 = br_ue(&br);
	if(log2_max_poc_lsb_minus4 > 12)
		return false;
	sps->log2_max_poc_lsb = log2_max_poc_lsb_minus4 + 4;
	unsigned sub_layer_ordering_info_present = br_u(&br, 1);
	for(unsigned i = sub_layer_ordering_info_present ? 0 : max_sub_layers_minus1; i <= max_sub_layers_minus1; i++)
	{
		br_ue(&br); br_ue(&br); br_ue(&br);
	}
	uint32_t log2_min_cb_minus3 = br_ue(&br);
	uint32_t log2_diff_max_min_cb = br_ue(&br);
	br_ue(&br); // log2_min_luma_transform_block_size_minus2
	br_ue(&br); // log2_diff_max_min_luma_transform_block_size
	br_ue(&br); // max_transform_hierarchy_depth_inter
	br_ue(&br); // max_transform_hierarchy_depth_intra
	if(log2_min_cb_minus3 + log2_diff_max_min_cb > 4) // CtbLog2SizeY <= 7 (allow up to 128)
		return false;
	unsigned ctb_log2 = log2_min_cb_minus3 + 3 + log2_diff_max_min_cb;
	uint32_t ctb = 1u << ctb_log2;
	if(width == 0 || height == 0 || width > 16888 || height > 16888)
		return false;
	sps->pic_size_in_ctbs = ((width + ctb - 1) / ctb) * ((height + ctb - 1) / ctb);
	if(br_u(&br, 1)) // scaling_list_enabled_flag
		if(br_u(&br, 1)) // sps_scaling_list_data_present_flag
			hevc_skip_scaling_list_data(&br);
	br_skip(&br, 1); // amp_enabled_flag
	sps->sao_enabled = br_u(&br, 1);
	if(br_u(&br, 1)) // pcm_enabled_flag
	{
		br_skip(&br, 4 + 4);
		br_ue(&br); br_ue(&br);
		br_skip(&br, 1);
	}
	uint32_t num_st_rps = br_ue(&br);
	if(br.err || num_st_rps > HEVC_MAX_ST_RPS)
		return false;
	sps->num_st_rps = num_st_rps;
	for(unsigned i = 0; i < num_st_rps; i++)
		if(!hevc_parse_st_rps(&br, sps, i, num_st_rps))
			return false;
	sps->long_term_present = br_u(&br, 1);
	if(sps->long_term_present)
	{
		uint32_t n = br_ue(&br);
		if(n > HEVC_MAX_LT_SPS)
			return false;
		sps->num_lt_sps = n;
		for(unsigned i = 0; i < n; i++)
		{
			br_skip(&br, sps->log2_max_poc_lsb); // lt_ref_pic_poc_lsb_sps
			sps->lt_used_sps[i] = br_u(&br, 1);
		}
	}
	sps->temporal_mvp_enabled = br_u(&br, 1);
	if(br.err)
		return false;
	sps->valid = true;
	qd->hevc_sps[sps_id] = *sps;
	return true;
}

static bool hevc_parse_pps(QpDiag *qd, const uint8_t *rbsp, size_t size)
{
	BitReader br;
	br_init(&br, rbsp, size);
	br_skip(&br, 16); // NAL header
	HevcPps pps;
	memset(&pps, 0, sizeof(pps));
	uint32_t pps_id = br_ue(&br);
	pps.sps_id = br_ue(&br);
	if(br.err || pps_id >= HEVC_MAX_PPS || pps.sps_id >= HEVC_MAX_SPS)
		return false;
	pps.dependent_slice_segments_enabled = br_u(&br, 1);
	pps.output_flag_present = br_u(&br, 1);
	pps.num_extra_slice_header_bits = br_u(&br, 3);
	br_skip(&br, 1); // sign_data_hiding_enabled_flag
	pps.cabac_init_present = br_u(&br, 1);
	pps.num_ref_idx_l0_default_minus1 = br_ue(&br);
	pps.num_ref_idx_l1_default_minus1 = br_ue(&br);
	if(pps.num_ref_idx_l0_default_minus1 > 14 || pps.num_ref_idx_l1_default_minus1 > 14)
		return false;
	pps.init_qp_minus26 = br_se(&br);
	if(pps.init_qp_minus26 < -26 - 48 || pps.init_qp_minus26 > 25)
		return false;
	br_skip(&br, 1); // constrained_intra_pred_flag
	br_skip(&br, 1); // transform_skip_enabled_flag
	pps.cu_qp_delta_enabled = br_u(&br, 1);
	if(pps.cu_qp_delta_enabled)
		br_ue(&br); // diff_cu_qp_delta_depth
	br_se(&br); // pps_cb_qp_offset
	br_se(&br); // pps_cr_qp_offset
	br_skip(&br, 1); // pps_slice_chroma_qp_offsets_present_flag
	pps.weighted_pred = br_u(&br, 1);
	pps.weighted_bipred = br_u(&br, 1);
	br_skip(&br, 1); // transquant_bypass_enabled_flag
	unsigned tiles_enabled = br_u(&br, 1);
	br_skip(&br, 1); // entropy_coding_sync_enabled_flag
	if(tiles_enabled)
	{
		uint32_t cols = br_ue(&br);
		uint32_t rows = br_ue(&br);
		if(cols > 64 || rows > 64)
			return false;
		if(!br_u(&br, 1)) // uniform_spacing_flag
		{
			for(unsigned i = 0; i < cols; i++)
				br_ue(&br);
			for(unsigned i = 0; i < rows; i++)
				br_ue(&br);
		}
		br_skip(&br, 1); // loop_filter_across_tiles_enabled_flag
	}
	br_skip(&br, 1); // pps_loop_filter_across_slices_enabled_flag
	if(br_u(&br, 1)) // deblocking_filter_control_present_flag
	{
		br_skip(&br, 1); // deblocking_filter_override_enabled_flag
		if(!br_u(&br, 1)) // pps_deblocking_filter_disabled_flag
		{
			br_se(&br); br_se(&br);
		}
	}
	if(br_u(&br, 1)) // pps_scaling_list_data_present_flag
		hevc_skip_scaling_list_data(&br);
	pps.lists_modification_present = br_u(&br, 1);
	if(br.err)
		return false;
	pps.valid = true;
	qd->hevc_pps[pps_id] = pps;
	return true;
}

static bool hevc_skip_pred_weight_table(BitReader *br, const HevcSps *sps, QpDiagSliceType slice_type, unsigned l0_minus1, unsigned l1_minus1)
{
	br_ue(br); // luma_log2_weight_denom
	if(sps->chroma_array_type != 0)
		br_se(br); // delta_chroma_log2_weight_denom
	for(unsigned list = 0; list < (slice_type == QPDIAG_SLICE_B ? 2u : 1u); list++)
	{
		unsigned n = (list == 0 ? l0_minus1 : l1_minus1) + 1;
		uint8_t luma[16], chroma[16] = { 0 };
		for(unsigned i = 0; i < n; i++)
			luma[i] = br_u(br, 1);
		if(sps->chroma_array_type != 0)
			for(unsigned i = 0; i < n; i++)
				chroma[i] = br_u(br, 1);
		for(unsigned i = 0; i < n && !br->err; i++)
		{
			if(luma[i])
			{
				br_se(br); br_se(br);
			}
			if(chroma[i])
			{
				br_se(br); br_se(br); br_se(br); br_se(br);
			}
		}
	}
	return !br->err;
}

static QpDiagResult hevc_parse_slice(QpDiag *qd, unsigned nal_type, const uint8_t *rbsp, size_t size, QpDiagFrame *out)
{
	BitReader br;
	br_init(&br, rbsp, size);
	br_skip(&br, 16); // NAL header
	unsigned first_slice_segment_in_pic = br_u(&br, 1);
	if(nal_type >= 16 && nal_type <= 23)
		br_skip(&br, 1); // no_output_of_prior_pics_flag
	uint32_t pps_id = br_ue(&br);
	if(br.err || pps_id >= HEVC_MAX_PPS || !qd->hevc_pps[pps_id].valid)
		return QPDIAG_FAIL;
	const HevcPps *pps = &qd->hevc_pps[pps_id];
	const HevcSps *sps = &qd->hevc_sps[pps->sps_id];
	if(!sps->valid)
		return QPDIAG_FAIL;
	if(!first_slice_segment_in_pic)
	{
		if(pps->dependent_slice_segments_enabled && br_u(&br, 1))
			return QPDIAG_FAIL; // dependent slice segment: no own QP
		br_skip(&br, ceil_log2(sps->pic_size_in_ctbs)); // slice_segment_address
	}
	br_skip(&br, pps->num_extra_slice_header_bits); // slice_reserved_flag
	uint32_t slice_type_raw = br_ue(&br); // 0 B, 1 P, 2 I
	if(slice_type_raw > 2)
		return QPDIAG_FAIL;
	QpDiagSliceType slice_type = slice_type_raw == 0 ? QPDIAG_SLICE_B : slice_type_raw == 1 ? QPDIAG_SLICE_P : QPDIAG_SLICE_I;
	if(pps->output_flag_present)
		br_skip(&br, 1); // pic_output_flag
	if(sps->separate_colour_plane)
		br_skip(&br, 2); // colour_plane_id
	bool idr = nal_type == 19 || nal_type == 20;
	bool slice_temporal_mvp = false;
	unsigned num_pic_total_curr = 0;
	if(!idr)
	{
		br_skip(&br, sps->log2_max_poc_lsb); // slice_pic_order_cnt_lsb
		const StRps *rps;
		if(!br_u(&br, 1)) // short_term_ref_pic_set_sps_flag
		{
			// slice-level set lives at index num_st_rps of a scratch copy (the SPS is const here)
			HevcSps *scratch = &qd->hevc_sps_tmp;
			memcpy(scratch->st_rps, sps->st_rps, sizeof(StRps) * sps->num_st_rps);
			if(!hevc_parse_st_rps(&br, scratch, sps->num_st_rps, sps->num_st_rps))
				return QPDIAG_FAIL;
			rps = &scratch->st_rps[sps->num_st_rps];
			for(unsigned i = 0; i < rps->num_negative; i++)
				num_pic_total_curr += rps->used_s0[i];
			for(unsigned i = 0; i < rps->num_positive; i++)
				num_pic_total_curr += rps->used_s1[i];
		}
		else
		{
			if(sps->num_st_rps == 0)
				return QPDIAG_FAIL;
			unsigned idx = 0;
			if(sps->num_st_rps > 1)
				idx = br_u(&br, ceil_log2(sps->num_st_rps));
			if(idx >= sps->num_st_rps)
				return QPDIAG_FAIL;
			rps = &sps->st_rps[idx];
			for(unsigned i = 0; i < rps->num_negative; i++)
				num_pic_total_curr += rps->used_s0[i];
			for(unsigned i = 0; i < rps->num_positive; i++)
				num_pic_total_curr += rps->used_s1[i];
		}
		if(sps->long_term_present)
		{
			uint32_t num_lt_sps = 0;
			if(sps->num_lt_sps > 0)
				num_lt_sps = br_ue(&br);
			uint32_t num_lt_pics = br_ue(&br);
			if(num_lt_sps > sps->num_lt_sps || num_lt_sps + num_lt_pics > 32)
				return QPDIAG_FAIL;
			for(unsigned i = 0; i < num_lt_sps + num_lt_pics; i++)
			{
				if(i < num_lt_sps)
				{
					unsigned lt_idx = 0;
					if(sps->num_lt_sps > 1)
						lt_idx = br_u(&br, ceil_log2(sps->num_lt_sps));
					if(lt_idx >= sps->num_lt_sps)
						return QPDIAG_FAIL;
					num_pic_total_curr += sps->lt_used_sps[lt_idx];
				}
				else
				{
					br_skip(&br, sps->log2_max_poc_lsb); // poc_lsb_lt
					num_pic_total_curr += br_u(&br, 1); // used_by_curr_pic_lt_flag
				}
				if(br_u(&br, 1)) // delta_poc_msb_present_flag
					br_ue(&br); // delta_poc_msb_cycle_lt
			}
		}
		if(sps->temporal_mvp_enabled)
			slice_temporal_mvp = br_u(&br, 1);
	}
	if(sps->sao_enabled)
	{
		br_skip(&br, 1); // slice_sao_luma_flag
		if(sps->chroma_array_type != 0)
			br_skip(&br, 1); // slice_sao_chroma_flag
	}
	if(slice_type != QPDIAG_SLICE_I)
	{
		bool b = slice_type == QPDIAG_SLICE_B;
		unsigned l0 = pps->num_ref_idx_l0_default_minus1, l1 = pps->num_ref_idx_l1_default_minus1;
		if(br_u(&br, 1)) // num_ref_idx_active_override_flag
		{
			l0 = br_ue(&br);
			if(b)
				l1 = br_ue(&br);
		}
		if(l0 > 14 || l1 > 14)
			return QPDIAG_FAIL;
		if(pps->lists_modification_present && num_pic_total_curr > 1)
		{
			unsigned bits = ceil_log2(num_pic_total_curr);
			if(br_u(&br, 1)) // ref_pic_list_modification_flag_l0
				for(unsigned i = 0; i <= l0; i++)
					br_skip(&br, bits);
			if(b && br_u(&br, 1)) // ref_pic_list_modification_flag_l1
				for(unsigned i = 0; i <= l1; i++)
					br_skip(&br, bits);
		}
		if(b)
			br_skip(&br, 1); // mvd_l1_zero_flag
		if(pps->cabac_init_present)
			br_skip(&br, 1); // cabac_init_flag
		if(slice_temporal_mvp)
		{
			unsigned collocated_from_l0 = 1;
			if(b)
				collocated_from_l0 = br_u(&br, 1);
			if((collocated_from_l0 && l0 > 0) || (!collocated_from_l0 && l1 > 0))
				br_ue(&br); // collocated_ref_idx
		}
		if((pps->weighted_pred && slice_type == QPDIAG_SLICE_P) || (pps->weighted_bipred && b))
			if(!hevc_skip_pred_weight_table(&br, sps, slice_type, l0, l1))
				return QPDIAG_FAIL;
		br_ue(&br); // five_minus_max_num_merge_cand
	}
	int32_t slice_qp_delta = br_se(&br);
	if(br.err)
		return QPDIAG_FAIL;
	int qp = 26 + pps->init_qp_minus26 + slice_qp_delta;
	int qp_min = -6 * ((int)sps->bit_depth - 8);
	if(qp < qp_min || qp > 51)
		return QPDIAG_FAIL;
	out->qp = qp;
	out->slice_type = slice_type;
	out->idr = idr;
	out->bit_depth = (int)sps->bit_depth;
	out->cu_qp_delta = pps->cu_qp_delta_enabled;
	return QPDIAG_OK;
}

// ---------------------------------------------------------------------------------------------
// H.264

static void h264_skip_scaling_list(BitReader *br, unsigned size)
{
	int last = 8, next = 8;
	for(unsigned j = 0; j < size && !br->err; j++)
	{
		if(next != 0)
		{
			int64_t delta = br_se(br);
			next = (int)(((last + delta) % 256 + 256) % 256);
		}
		last = next == 0 ? last : next;
	}
}

static bool h264_parse_sps(QpDiag *qd, const uint8_t *rbsp, size_t size)
{
	BitReader br;
	br_init(&br, rbsp, size);
	br_skip(&br, 8); // NAL header
	unsigned profile_idc = br_u(&br, 8);
	br_skip(&br, 8 + 8); // constraint flags, level_idc
	uint32_t sps_id = br_ue(&br);
	if(br.err || sps_id >= H264_MAX_SPS)
		return false;
	H264Sps sps;
	memset(&sps, 0, sizeof(sps));
	uint32_t chroma_format_idc = 1;
	uint32_t bit_depth_luma_minus8 = 0;
	if(profile_idc == 100 || profile_idc == 110 || profile_idc == 122 || profile_idc == 244 || profile_idc == 44
		|| profile_idc == 83 || profile_idc == 86 || profile_idc == 118 || profile_idc == 128 || profile_idc == 138
		|| profile_idc == 139 || profile_idc == 134 || profile_idc == 135)
	{
		chroma_format_idc = br_ue(&br);
		if(chroma_format_idc > 3)
			return false;
		if(chroma_format_idc == 3)
			sps.separate_colour_plane = br_u(&br, 1);
		bit_depth_luma_minus8 = br_ue(&br);
		br_ue(&br); // bit_depth_chroma_minus8
		br_skip(&br, 1); // qpprime_y_zero_transform_bypass_flag
		if(br_u(&br, 1)) // seq_scaling_matrix_present_flag
		{
			unsigned n = chroma_format_idc != 3 ? 8 : 12;
			for(unsigned i = 0; i < n; i++)
				if(br_u(&br, 1))
					h264_skip_scaling_list(&br, i < 6 ? 16 : 64);
		}
	}
	if(bit_depth_luma_minus8 > 6)
		return false;
	sps.bit_depth = 8 + bit_depth_luma_minus8;
	sps.chroma_array_type = sps.separate_colour_plane ? 0 : chroma_format_idc;
	uint32_t log2_max_frame_num_minus4 = br_ue(&br);
	if(log2_max_frame_num_minus4 > 12)
		return false;
	sps.log2_max_frame_num = log2_max_frame_num_minus4 + 4;
	sps.poc_type = br_ue(&br);
	if(sps.poc_type > 2)
		return false;
	if(sps.poc_type == 0)
	{
		uint32_t v = br_ue(&br);
		if(v > 12)
			return false;
		sps.log2_max_poc_lsb = v + 4;
	}
	else if(sps.poc_type == 1)
	{
		sps.delta_pic_order_always_zero = br_u(&br, 1);
		br_se(&br); // offset_for_non_ref_pic
		br_se(&br); // offset_for_top_to_bottom_field
		uint32_t n = br_ue(&br);
		if(n > 255)
			return false;
		for(unsigned i = 0; i < n; i++)
			br_se(&br);
	}
	br_ue(&br); // max_num_ref_frames
	br_skip(&br, 1); // gaps_in_frame_num_value_allowed_flag
	br_ue(&br); // pic_width_in_mbs_minus1
	br_ue(&br); // pic_height_in_map_units_minus1
	sps.frame_mbs_only = br_u(&br, 1);
	if(br.err)
		return false;
	sps.valid = true;
	qd->h264_sps[sps_id] = sps;
	return true;
}

static bool h264_parse_pps(QpDiag *qd, const uint8_t *rbsp, size_t size)
{
	BitReader br;
	br_init(&br, rbsp, size);
	br_skip(&br, 8); // NAL header
	H264Pps pps;
	memset(&pps, 0, sizeof(pps));
	uint32_t pps_id = br_ue(&br);
	pps.sps_id = br_ue(&br);
	if(br.err || pps_id >= H264_MAX_PPS || pps.sps_id >= H264_MAX_SPS)
		return false;
	pps.entropy_coding_mode = br_u(&br, 1);
	pps.bottom_field_pic_order_in_frame_present = br_u(&br, 1);
	uint32_t num_slice_groups_minus1 = br_ue(&br);
	if(num_slice_groups_minus1 > 7)
		return false;
	if(num_slice_groups_minus1 > 0)
	{
		uint32_t map_type = br_ue(&br);
		if(map_type == 0)
			for(unsigned i = 0; i <= num_slice_groups_minus1; i++)
				br_ue(&br); // run_length_minus1
		else if(map_type == 2)
			for(unsigned i = 0; i < num_slice_groups_minus1; i++)
			{
				br_ue(&br); br_ue(&br);
			}
		else if(map_type >= 3 && map_type <= 5)
		{
			br_skip(&br, 1);
			br_ue(&br);
		}
		else if(map_type == 6)
		{
			uint32_t n = br_ue(&br);
			if(n > 139264)
				return false;
			unsigned bits = ceil_log2(num_slice_groups_minus1 + 1);
			for(uint32_t i = 0; i <= n && !br.err; i++)
				br_skip(&br, bits);
		}
		else if(map_type > 6)
			return false;
	}
	pps.num_ref_idx_l0_default_minus1 = br_ue(&br);
	pps.num_ref_idx_l1_default_minus1 = br_ue(&br);
	if(pps.num_ref_idx_l0_default_minus1 > 31 || pps.num_ref_idx_l1_default_minus1 > 31)
		return false;
	pps.weighted_pred = br_u(&br, 1);
	pps.weighted_bipred_idc = br_u(&br, 2);
	pps.pic_init_qp_minus26 = br_se(&br);
	if(pps.pic_init_qp_minus26 < -26 - 36 || pps.pic_init_qp_minus26 > 25)
		return false;
	br_se(&br); // pic_init_qs_minus26
	br_se(&br); // chroma_qp_index_offset
	br_skip(&br, 1); // deblocking_filter_control_present_flag
	br_skip(&br, 1); // constrained_intra_pred_flag
	pps.redundant_pic_cnt_present = br_u(&br, 1);
	if(br.err)
		return false;
	pps.valid = true;
	qd->h264_pps[pps_id] = pps;
	return true;
}

static QpDiagResult h264_parse_slice(QpDiag *qd, unsigned nal_ref_idc, unsigned nal_type, const uint8_t *rbsp, size_t size, QpDiagFrame *out)
{
	BitReader br;
	br_init(&br, rbsp, size);
	br_skip(&br, 8); // NAL header
	br_ue(&br); // first_mb_in_slice
	uint32_t slice_type_raw = br_ue(&br);
	uint32_t pps_id = br_ue(&br);
	if(br.err || slice_type_raw > 9 || pps_id >= H264_MAX_PPS || !qd->h264_pps[pps_id].valid)
		return QPDIAG_FAIL;
	const H264Pps *pps = &qd->h264_pps[pps_id];
	const H264Sps *sps = &qd->h264_sps[pps->sps_id];
	if(!sps->valid)
		return QPDIAG_FAIL;
	unsigned st = slice_type_raw % 5; // 0 P, 1 B, 2 I, 3 SP, 4 SI
	bool idr = nal_type == 5;
	if(sps->separate_colour_plane)
		br_skip(&br, 2); // colour_plane_id
	br_skip(&br, sps->log2_max_frame_num); // frame_num
	bool field_pic = false;
	if(!sps->frame_mbs_only)
	{
		field_pic = br_u(&br, 1);
		if(field_pic)
			br_skip(&br, 1); // bottom_field_flag
	}
	if(idr)
		br_ue(&br); // idr_pic_id
	if(sps->poc_type == 0)
	{
		br_skip(&br, sps->log2_max_poc_lsb);
		if(pps->bottom_field_pic_order_in_frame_present && !field_pic)
			br_se(&br); // delta_pic_order_cnt_bottom
	}
	if(sps->poc_type == 1 && !sps->delta_pic_order_always_zero)
	{
		br_se(&br);
		if(pps->bottom_field_pic_order_in_frame_present && !field_pic)
			br_se(&br);
	}
	if(pps->redundant_pic_cnt_present)
		br_ue(&br);
	if(st == 1)
		br_skip(&br, 1); // direct_spatial_mv_pred_flag
	unsigned l0 = pps->num_ref_idx_l0_default_minus1, l1 = pps->num_ref_idx_l1_default_minus1;
	if(st == 0 || st == 3 || st == 1)
	{
		if(br_u(&br, 1)) // num_ref_idx_active_override_flag
		{
			l0 = br_ue(&br);
			if(st == 1)
				l1 = br_ue(&br);
		}
	}
	if(l0 > 31 || l1 > 31)
		return QPDIAG_FAIL;
	// ref_pic_list_modification
	for(unsigned list = 0; list < 2; list++)
	{
		if(list == 0 && (st == 2 || st == 4))
			continue;
		if(list == 1 && st != 1)
			continue;
		if(br_u(&br, 1)) // ref_pic_list_modification_flag_lX
		{
			unsigned guard = 0;
			for(;;)
			{
				uint32_t idc = br_ue(&br);
				if(br.err || ++guard > 100)
					return QPDIAG_FAIL;
				if(idc == 3)
					break;
				if(idc > 5)
					return QPDIAG_FAIL;
				br_ue(&br); // abs_diff_pic_num_minus1 / long_term_pic_num / abs_diff_view_idx_minus1
			}
		}
	}
	if((pps->weighted_pred && (st == 0 || st == 3)) || (pps->weighted_bipred_idc == 1 && st == 1))
	{
		br_ue(&br); // luma_log2_weight_denom
		if(sps->chroma_array_type != 0)
			br_ue(&br); // chroma_log2_weight_denom
		for(unsigned list = 0; list < (st == 1 ? 2u : 1u); list++)
		{
			unsigned n = (list == 0 ? l0 : l1) + 1;
			for(unsigned i = 0; i < n && !br.err; i++)
			{
				if(br_u(&br, 1))
				{
					br_se(&br); br_se(&br);
				}
				if(sps->chroma_array_type != 0 && br_u(&br, 1))
				{
					br_se(&br); br_se(&br); br_se(&br); br_se(&br);
				}
			}
		}
	}
	if(nal_ref_idc != 0)
	{
		// dec_ref_pic_marking
		if(idr)
			br_skip(&br, 2); // no_output_of_prior_pics_flag, long_term_reference_flag
		else if(br_u(&br, 1)) // adaptive_ref_pic_marking_mode_flag
		{
			unsigned guard = 0;
			for(;;)
			{
				uint32_t op = br_ue(&br);
				if(br.err || ++guard > 100 || op > 6)
					return QPDIAG_FAIL;
				if(op == 0)
					break;
				if(op == 1 || op == 3)
					br_ue(&br); // difference_of_pic_nums_minus1
				if(op == 2)
					br_ue(&br); // long_term_pic_num
				if(op == 3 || op == 6)
					br_ue(&br); // long_term_frame_idx
				if(op == 4)
					br_ue(&br); // max_long_term_frame_idx_plus1
			}
		}
	}
	if(pps->entropy_coding_mode && st != 2 && st != 4)
		br_ue(&br); // cabac_init_idc
	int32_t slice_qp_delta = br_se(&br);
	if(br.err)
		return QPDIAG_FAIL;
	int qp = 26 + pps->pic_init_qp_minus26 + slice_qp_delta;
	int qp_min = -6 * ((int)sps->bit_depth - 8);
	if(qp < qp_min || qp > 51)
		return QPDIAG_FAIL;
	out->qp = qp;
	out->slice_type = st == 1 ? QPDIAG_SLICE_B : (st == 2 || st == 4) ? QPDIAG_SLICE_I : QPDIAG_SLICE_P;
	out->idr = idr;
	out->bit_depth = (int)sps->bit_depth;
	out->cu_qp_delta = true; // mb_qp_delta is always part of the H.264 macroblock syntax
	return QPDIAG_OK;
}

// ---------------------------------------------------------------------------------------------

QpDiag *qpdiag_new(bool hevc)
{
	QpDiag *qd = calloc(1, sizeof(QpDiag));
	if(qd)
		qd->hevc = hevc;
	return qd;
}

void qpdiag_free(QpDiag *qd)
{
	free(qd);
}

QpDiagResult qpdiag_parse(QpDiag *qd, const uint8_t *data, size_t size, QpDiagFrame *out)
{
	if(!qd || !data || !out)
		return QPDIAG_FAIL;
	const uint8_t *end = data + size;
	const uint8_t *nal = find_start_code(data, end);
	for(unsigned count = 0; nal && nal < end && count < QPDIAG_MAX_NALS; count++)
	{
		size_t avail = (size_t)(end - nal);
		if(qd->hevc)
		{
			if(avail < 3)
				return QPDIAG_FAIL;
			unsigned type = (nal[0] >> 1) & 0x3f;
			if(nal[0] & 0x80)
				return QPDIAG_FAIL; // forbidden_zero_bit
			if(type < 32)
			{
				if(type > 21 || (type > 9 && type < 16))
					return QPDIAG_FAIL; // reserved VCL types
				size_t n = nal_unescape(nal, avail, qd->rbsp, QPDIAG_SLICE_RBSP_MAX);
				return hevc_parse_slice(qd, type, qd->rbsp, n, out);
			}
			const uint8_t *next = find_start_code(nal, end);
			if(type == 33 || type == 34)
			{
				size_t len = next ? (size_t)(next - 3 - nal) : avail;
				size_t n = nal_unescape(nal, len, qd->rbsp, QPDIAG_PS_RBSP_MAX);
				if(type == 33)
					hevc_parse_sps(qd, qd->rbsp, n);
				else
					hevc_parse_pps(qd, qd->rbsp, n);
			}
			nal = next;
		}
		else
		{
			if(avail < 2)
				return QPDIAG_FAIL;
			if(nal[0] & 0x80)
				return QPDIAG_FAIL;
			unsigned ref_idc = (nal[0] >> 5) & 3;
			unsigned type = nal[0] & 0x1f;
			if(type >= 1 && type <= 5)
			{
				if(type != 1 && type != 5)
					return QPDIAG_FAIL; // data partitioning: not used by consoles
				size_t n = nal_unescape(nal, avail, qd->rbsp, QPDIAG_SLICE_RBSP_MAX);
				return h264_parse_slice(qd, ref_idc, type, qd->rbsp, n, out);
			}
			const uint8_t *next = find_start_code(nal, end);
			if(type == 7 || type == 8)
			{
				size_t len = next ? (size_t)(next - 3 - nal) : avail;
				size_t n = nal_unescape(nal, len, qd->rbsp, QPDIAG_PS_RBSP_MAX);
				if(type == 7)
					h264_parse_sps(qd, qd->rbsp, n);
				else
					h264_parse_pps(qd, qd->rbsp, n);
			}
			nal = next;
		}
	}
	return QPDIAG_NO_SLICE;
}

void qpdiag_account(QpDiag *qd, const uint8_t *data, size_t size)
{
	if(!qd)
		return;
	QpDiagFrame f;
	QpDiagResult r = qpdiag_parse(qd, data, size, &f);
	if(r == QPDIAG_NO_SLICE)
	{
		qd->no_slice++;
		return;
	}
	qd->frames++;
	if(r != QPDIAG_OK)
	{
		qd->fails++;
		return;
	}
	if(f.idr)
		qd->idr++;
	if(f.slice_type == QPDIAG_SLICE_I)
		qd->intra++;
	qd->bit_depth = f.bit_depth;
	qd->cu_qp_delta = f.cu_qp_delta;
	if(qd->n < QPDIAG_WINDOW_MAX)
	{
		qd->qp[qd->n] = f.qp;
		qd->bytes[qd->n] = (uint32_t)(size > UINT32_MAX ? UINT32_MAX : size);
		qd->n++;
	}
}

static int cmp_int(const void *a, const void *b)
{
	int x = *(const int *)a, y = *(const int *)b;
	return x < y ? -1 : x > y;
}

static int cmp_u32(const void *a, const void *b)
{
	uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
	return x < y ? -1 : x > y;
}

bool qpdiag_report(QpDiag *qd, char *buf, size_t buf_size)
{
	if(!qd || !buf || buf_size == 0)
		return false;
	if(qd->frames == 0)
	{
		qd->no_slice = 0;
		return false;
	}
	int n = qd->n;
	double qp_sum = 0, bytes_sum = 0;
	for(int i = 0; i < n; i++)
	{
		qp_sum += qd->qp[i];
		bytes_sum += qd->bytes[i];
	}
	qsort(qd->qp, n, sizeof(int), cmp_int);
	qsort(qd->bytes, n, sizeof(uint32_t), cmp_u32);
#define PCT(arr, p) (n ? (arr)[(int)((p) * n) < n ? (int)((p) * n) : n - 1] : 0)
	const char *codec = !qd->hevc ? "h264" : qd->bit_depth > 8 ? "hevc-main10" : "hevc";
	snprintf(buf, buf_size,
		"frames=%d qp_avg=%.1f qp_min=%d qp_p10=%d qp_p50=%d qp_p90=%d qp_max=%d kb_avg=%.1f kb_p90=%.1f idr=%d intra=%d fail=%d cuqp=%d codec=%s",
		qd->frames, n ? qp_sum / n : 0.0, n ? qd->qp[0] : 0, PCT(qd->qp, 0.10), PCT(qd->qp, 0.50), PCT(qd->qp, 0.90), n ? qd->qp[n - 1] : 0,
		n ? bytes_sum / n / 1024.0 : 0.0, PCT(qd->bytes, 0.90) / 1024.0, qd->idr, qd->intra, qd->fails, qd->cu_qp_delta ? 1 : 0, codec);
#undef PCT
	qd->n = qd->frames = qd->fails = qd->idr = qd->intra = qd->no_slice = 0;
	return true;
}
