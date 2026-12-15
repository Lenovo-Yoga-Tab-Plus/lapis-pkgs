# SPDX-License-Identifier: BSD-3-Clause
dnl TB520FU stock DeviceTX_VI_TX (SG 0xB00000D5) Awinic IV-sense graph:
dnl TDM_TX(0x433A) -> AW_VI(0x4026) -> SPLITTER(0x4763) -> LOG(0x4587).
dnl The AW_VI module feeds IV (voltage/current) sense data from the six
dnl AW88461 amps to the ADSP SmartPA (AW_SKT in SG 0xB0000002). Its
dnl calibration record (0x4026/0x10013D13) rides in
dnl tb520fu-aw88461-speaker-cal.bin; the q6apm loader skips records whose
dnl instance is absent from the graph being opened.
include(`audioreach/audioreach.m4') dnl
include(`util/pcm.m4') dnl
include(`audioreach/subgraph.m4') dnl
include(`audioreach/container.m4') dnl
include(`audioreach/module_log.m4') dnl
include(`audioreach/module_tdm.m4') dnl
include(`audioreach/module_generic.m4') dnl
include(`util/mixer.m4') dnl

undefine(`LOG_MODULE_IID') dnl
undefine(`TDM_MODULE_IID') dnl
undefine(`SPLITTER_MODULE_IID') dnl
undefine(`AW_VI_MODULE_IID') dnl
undefine(`SG_INDEX') dnl
undefine(`CONTAINER_INDEX') dnl
undefine(`MOD_INDEX') dnl

define(`DEVICE_PERF_MODE', APM_SG_PERF_MODE_LOW_LATENCY) dnl
define(`DEVICE_DIRECTION', APM_SUB_GRAPH_DIRECTION_TX) dnl
define(`CONT_SENARIO_ID', APM_SUB_GRAPH_SID_AUDIO_RECORD) dnl
define(`CONT_CAP', `ifelse(LPASS_VER_COMPAT, 110000, APM_CONTAINER_TYPE_ID_GC, APM_CONTAINER_CAP_ID_EP)') dnl
define(`CONT_POSITION', APM_CONT_GRAPH_POS_GLOBAL_DEV)dnl
define(`DEVICE_DOMAIN_ID', APM_PROC_DOMAIN_ID_ADSP) dnl
define(`CONT_STACK_SIZE', 8192) dnl
define(`MODULE_ID_AW_VI', `0x10013D00') dnl
dnl Exact instance IDs from stock TB520FU QRD_acdb_cal.acdb SG 0xB00000D5.
define(`TDM_MODULE_IID', 0x0000433A) dnl
define(`AW_VI_MODULE_IID', 0x00004026) dnl
define(`SPLITTER_MODULE_IID', 0x00004763) dnl
define(`LOG_MODULE_IID', 0x00004587) dnl
define(`SG_INDEX', 1) dnl
define(`CONTAINER_INDEX', 1) dnl
define(`MOD_INDEX', 1) dnl

dnl AR_MODULE_TDM_SOURCE(index, sgidx, container-idx, iid,
dnl max-ip-ports, max-op-ports, src-port, dst-port,
dnl hw-if-type, hw-if-idx, data-format, sync-src, ctrl-data-out-enable,
dnl slot-mask, slots-per-frame, slot-width, sync-mode,
dnl invert-sync-pulse, sync-data-delay, active-lane-mask, device-name, dst-iid)
define(`AR_MODULE_TDM_SOURCE',
`'
`SectionVendorTuples."NAME_PREFIX.tdm_tx$1_tuples" {'
`        tokens "audioreach_tokens"'
`'
`        tuples."word.u32_data" {'
`                AR_TKN_U32_MODULE_INSTANCE_ID STR($4)'
`                AR_TKN_U32_MODULE_ID STR(MODULE_ID_TDM_SOURCE)'
`                AR_TKN_U32_MODULE_MAX_IP_PORTS STR($5)'
`                AR_TKN_U32_MODULE_MAX_OP_PORTS STR($6)'
`                AR_TKN_U32_MODULE_SRC_OP_PORT_ID STR($7)'
`                AR_TKN_U32_MODULE_DST_IN_PORT_ID STR($8)'
`                AR_TKN_U32_MODULE_SRC_INSTANCE_ID STR($4)'
`                AR_TKN_U32_MODULE_DST_INSTANCE_ID STR($22)'
`                AR_TKN_U32_MODULE_HW_IF_TYPE STR($9)'
`                AR_TKN_U32_MODULE_HW_IF_IDX STR($10)'
`                AR_TKN_U32_MODULE_FMT_DATA STR($11)'
`                AR_TKN_U32_MODULE_SYNC_SRC STR($12)'
`                AR_TKN_U32_MODULE_CTRL_DATA_OUT_ENABLE STR($13)'
`                AR_TKN_U32_MODULE_SLOT_MASK STR($14)'
`                AR_TKN_U32_MODULE_NSLOTS_PER_FRAME STR($15)'
`                AR_TKN_U32_MODULE_SLOT_WIDTH STR($16)'
`                AR_TKN_U32_MODULE_SYNC_MODE STR($17)'
`                AR_TKN_U32_MODULE_CTRL_INVERT_SYNC_PULSE STR($18)'
`                AR_TKN_U32_MODULE_CTRL_SYNC_DATA_DELAY STR($19)'
`                AR_TKN_U32_MODULE_ACTIVE_LANE_MASK STR($20)'
`        }'
`}'
`'
`SectionData."NAME_PREFIX.tdm_tx$1_data" {'
`        tuples "NAME_PREFIX.tdm_tx$1_tuples"'
`}'
`'
`SectionWidget."NAME_PREFIX.tdm_tx$1" {'
`        index STR($1)'
`        type "aif_out"'
`        no_pm "true"'
`        stream_name "$21 Capture"'
`        subseq "10"'
`        data ['
`                "NAME_PREFIX.sub_graph$2_data"'
`                "NAME_PREFIX.container$3_data"'
`                "NAME_PREFIX.tdm_tx$1_data"'
`        ]'
`}')dnl

define(`DEVICE_CAPTURE_ROUTE',
`'
`SectionGraph."NAME_PREFIX.$1 $2 Graph" {'
`        index STR($1)'
`        lines ['
`                "NAME_PREFIX.tdm_tx$1, , $2 Capture"'
`                "NAME_PREFIX.aw_vi$1, , NAME_PREFIX.tdm_tx$1"'
`                "NAME_PREFIX.splitter$1, , NAME_PREFIX.aw_vi$1"'
`                "NAME_PREFIX.logger$1, , NAME_PREFIX.splitter$1"'
`        ]'
`}')

AR_SUBGRAPH(SG_INDEX, DEVICE_DAI_ID, SG_IID_START, DEVICE_PERF_MODE, DEVICE_DIRECTION, CONT_SENARIO_ID)
AR_CONTAINER(CONTAINER_INDEX, CONT_IID_START, CONT_CAP, CONT_STACK_SIZE, CONT_POSITION, DEVICE_DOMAIN_ID)
AR_MODULE_TDM_SOURCE(MOD_INDEX, SG_INDEX, CONTAINER_INDEX,
	TDM_MODULE_IID, 0, 1, 1, 2,
	DEVICE_INTF_TYPE, DEVICE_INTF_INDEX, DEVICE_DATA_FORMAT,
	DEVICE_AUDIO_IF_SYNC_SRC, DEVICE_AUDIO_IF_CTRL_DATA_OUT_ENABLE,
	DEVICE_AUDIO_IF_SLOT_MASK, DEVICE_AUDIO_IF_NSLOTS_PER_FRAME,
	DEVICE_AUDIO_IF_SLOT_WIDTH, DEVICE_AUDIO_IF_FRAME_SYNC_MODE,
	DEVICE_AUDIO_IF_CTRL_INVERT_SYNC_PULSE,
	DEVICE_AUDIO_IF_CTRL_SYNC_DATA_DELAY,
	DEVICE_AUDIO_IF_ACTIVE_LANE_MASK,
	`DEVICE_NAME', AW_VI_MODULE_IID)
AR_MODULE_GENERIC_CAIHONG_AW_CAL(MOD_INDEX, aw_vi, SG_INDEX, CONTAINER_INDEX,
	MODULE_ID_AW_VI, AW_VI_MODULE_IID, 1, 1, 1, 2, SPLITTER_MODULE_IID)
AR_MODULE_GENERIC(MOD_INDEX, splitter, SG_INDEX, CONTAINER_INDEX,
	MODULE_ID_SPLITTER, SPLITTER_MODULE_IID, 1, 1, 1, 2, LOG_MODULE_IID)
AR_MODULE_LOG(MOD_INDEX, SG_INDEX, CONTAINER_INDEX,
	LOG_MODULE_IID, 1, 1, 1, 2, 0x00001586, 1, 0, NONE_IID)
DEVICE_CAPTURE_MIXER(SG_INDEX, `MIXER_PREFIX')
DEVICE_CAPTURE_ROUTE(MOD_INDEX, `DEVICE_NAME')
