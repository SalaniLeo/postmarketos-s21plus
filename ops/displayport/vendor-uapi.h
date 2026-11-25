/* SPDX-License-Identifier: GPL-2.0-only */
/* UAPI layout copied from the prepared Proton kernel, r23 config. */
#include <stdint.h>
#include <stdbool.h>
#include <time.h>
#include <linux/videodev2.h>
#include <sys/ioctl.h>
typedef uint32_t u32; typedef uint64_t dma_addr_t;
#define MAX_PLANE_CNT 3
#define MAX_DECON_WIN 16
#define CONFIG_EXYNOS_SUPPORT_8K_SPLIT 1
#define CONFIG_EXYNOS_SUPPORT_VOTF_IN 1
#define CONFIG_MCD_PANEL 1
#define IS_ENABLED(x) x
struct decon_win_rect {
	int x;
	int y;
	u32 w;
	u32 h;
};
struct dpp_params {
	dma_addr_t addr[MAX_PLANE_CNT];
	int rot;
	int eq_mode;
	int comp_src;
	int hdr_std;
	u32 min_luminance;
	u32 max_luminance;
};
struct aux_frame {
	/* DMA infomation for 8k split */
	int spl_en;
	/* DMA/DPP infomation for 8k split */
	u32 padd_w;
	u32 padd_h;
	/* DPP infomation for 8k split */
	int spl_drtn;
};
struct decon_frame {
	int x;
	int y;
	u32 w;
	u32 h;
	u32 f_w;
	u32 f_h;
};
struct decon_win_config {
	enum {
		DECON_WIN_STATE_DISABLED = 0,
		DECON_WIN_STATE_COLOR,
		DECON_WIN_STATE_BUFFER,
		DECON_WIN_STATE_UPDATE,
		DECON_WIN_STATE_CURSOR,
		DECON_WIN_STATE_BUFFER_LIBREQ,
		DECON_WIN_STATE_MRESOL = 0x10000,
		DECON_WIN_STATE_VRR_NORMALMODE= 0x20000,
		DECON_WIN_STATE_VRR_HSMODE = 0x20001,
		DECON_WIN_STATE_VRR_PASSIVEMODE = 0x20002,
#ifdef CONFIG_SUPPORT_MASK_LAYER
		DECON_WIN_STATE_FINGERPRINT = 0x30000,
#endif
	} state;

	/* Reusability:This struct is used for IDMA and ODMA */
	union {
		__u32 color;
		struct {
			int				fd_idma[3];
			int				fd_hdr;
			int				acq_fence;
			int				rel_fence;
			int blending;
			/* channel id of DECON CHMAP */
			u32				channel;
			int format;
			struct dpp_params		dpp_parm;
			/* no read area of IDMA */
			struct decon_win_rect		block_area;
			struct decon_win_rect		transparent_area;
			struct decon_win_rect		opaque_area;
			/* source framebuffer coordinates */
			struct decon_frame		src;
#if defined(CONFIG_EXYNOS_SUPPORT_8K_SPLIT)
			/* auxiliary source framebuffer coordinates */
			struct aux_frame		aux_src;
#endif
		};
	};

	/* destination OSD coordinates */
	struct decon_frame dst;
	bool protection;
	bool compression;
	int plane_alpha;

#if defined(CONFIG_EXYNOS_SUPPORT_VOTF_IN)
	/* vOTF */
	bool votf_en;
	u32 votf_buf_idx;
#endif
};
struct decon_win_config_extra {
	int remained_frames;
	u32 reserved[7];
};
struct decon_win_config_data {
	int	retire_fence;
	int	fd_odma;
	u32	fps;
	struct decon_win_config config[MAX_DECON_WIN + 2];
#if IS_ENABLED(CONFIG_MCD_PANEL)
	struct decon_win_config_extra extra;
#endif
};
struct exynos_displayport_data {
	enum {
		EXYNOS_DISPLAYPORT_STATE_PRESET = 0,
		EXYNOS_DISPLAYPORT_STATE_ENUM_PRESET,
		EXYNOS_DISPLAYPORT_STATE_RECONNECTION,
		EXYNOS_DISPLAYPORT_STATE_HDR_INFO,
		EXYNOS_DISPLAYPORT_STATE_AUDIO,
	} state;
	struct	v4l2_dv_timings timings;
	struct	v4l2_enum_dv_timings etimings;
	__u32	audio_info;
	int hdr_support;
};
#define DP_GET _IOW('F',300,struct exynos_displayport_data)
#define DP_SET _IOW('F',301,struct exynos_displayport_data)
#define WIN_CONFIG _IOW('F',209,struct decon_win_config_data)
