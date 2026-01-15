// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2024, The Linux Foundation. All rights reserved.
 */

#include <linux/list.h>
#include <linux/of.h>
#include <linux/err.h>
#include <linux/slab.h>
#include <linux/string.h>

#include "sde_connector.h"
#include "dsi_display.h"
#include "dsi_panel.h"

const char *cmd_set_sfm_map[DSI_CMD_SFM_MAX] = {
	"set-frame-command",
	"disable-skip-frame-command",
	"get-reg2f-value-command",
	"get-reg6d-value-command",
	"switch-te-not-follow-source-command",
	"switch-te-follow-source-command",
	"switch-30hz-dimming-command",
	"switch-10hz-dimming-command",
	"switch-1hz-dimming-command",
	"switch-60hz-no-dimming-command",
	"switch-30hz-no-dimming-command",
	"switch-24hz-no-dimming-command",
	"switch-10hz-no-dimming-command",
	"switch-1hz-no-dimming-command",
};

extern struct dsi_panel *nt_panel;
extern struct sde_connector *panel_feature_sde_conn;

void nt_display_free_switch_cmds(struct dsi_panel *panel)
{
	int i;

	for (i = DSI_CMD_SET_FRAME; i < DSI_CMD_SFM_MAX; i++) {
		kfree(panel->nt_cmd_sets[i].cmds);
		panel->nt_cmd_sets[i].cmds = NULL;
		panel->nt_cmd_sets[i].count = 0;
	}
}

int nt_display_parse_switch_cmds(struct dsi_panel *panel)
{
	struct dsi_parser_utils *nt_utils = &panel->utils;
	struct dsi_display_refresh_rate_cmd_set *set;
	const char *string = NULL;
	int i, found = 0;

	nt_display_free_switch_cmds(panel);

	for (i = DSI_CMD_SET_FRAME; i < DSI_CMD_SFM_MAX; i++) {
		set = &panel->nt_cmd_sets[i];

		if (nt_utils->read_string(nt_utils->data,
				cmd_set_sfm_map[i], &string) || !string) {
			DSI_DEBUG("[%s] sfm set %d not in DT\n", panel->name, i);
			continue;
		}

		set->cmds = kstrdup(string, GFP_KERNEL);
		if (!set->cmds) {
			nt_display_free_switch_cmds(panel);
			return -ENOMEM;
		}
		set->count = strlen(set->cmds);
		found++;
	}

	return found ? 0 : -ENOENT;
}

static int nt_send(struct sde_connector *sde_conn, int index)
{
	struct dsi_display_refresh_rate_cmd_set *set;

	if (!nt_panel)
		return -ENODEV;

	set = &nt_panel->nt_cmd_sets[index];
	if (!set->cmds || !set->count)
		return -ENODATA;

	return nt_tx_cmd(sde_conn, set->cmds, set->count);
}

static int nt_recv(struct sde_connector *sde_conn, int index)
{
	struct dsi_display_refresh_rate_cmd_set *set;

	if (!nt_panel)
		return -ENODEV;

	set = &nt_panel->nt_cmd_sets[index];
	if (!set->cmds || !set->count)
		return -ENODATA;

	return nt_rx_cmd(sde_conn, set->cmds, set->count);
}

static int nt_send_pair(struct sde_connector *sde_conn, int first, int second)
{
	int rc;

	rc = nt_send(sde_conn, first);
	if (rc)
		return rc;

	return nt_send(sde_conn, second);
}

int set_refresh_rate(struct sde_connector *sde_conn, int index)
{
	u32 refresh_rate;
	int skip_flag = 0;
	int rc;

	if (!nt_panel)
		return -ENODEV;

	refresh_rate = dsi_panel_get_refresh_rate();
	if (refresh_rate == 90 || refresh_rate == 60) {
		SDE_ERROR("current refresh rate: %d, set to index %d failed\n",
				refresh_rate, index);
		return -EINVAL;
	}

	switch (index) {
	case 0:
		rc = nt_send(sde_conn, DSI_CMD_30HZ_DIMMING);
		break;
	case 1:
		rc = nt_send(sde_conn, DSI_CMD_10HZ_DIMMING);
		break;
	case 2:
		rc = nt_send(sde_conn, DSI_CMD_1HZ_DIMMING);
		break;
	case 7:
		rc = nt_send_pair(sde_conn, DSI_CMD_TE_FOLLOW_SOURCE,
				DSI_CMD_60HZ_NODIMMING);
		break;
	case 8:
		rc = nt_send_pair(sde_conn, DSI_CMD_TE_NOTFOLLOW_SOURCE,
				DSI_CMD_30HZ_NODIMMING);
		break;
	case 9:
		rc = nt_send(sde_conn, DSI_CMD_24HZ_NODIMMING);
		break;
	case 10:
		rc = nt_send_pair(sde_conn, DSI_CMD_TE_NOTFOLLOW_SOURCE,
				DSI_CMD_10HZ_NODIMMING);
		break;
	case 11:
		rc = nt_send(sde_conn, DSI_CMD_1HZ_NODIMMING);
		break;
	case 16:
		rc = nt_send(sde_conn, DSI_CMD_DISABLE_SKIP_FRAME_MODE);
		skip_flag = 1;
		break;
	default:
		SDE_ERROR("set refresh rate failed, invalid index: %d\n", index);
		return -EINVAL;
	}

	if (!skip_flag && !rc)
		rc = nt_send(sde_conn, DSI_CMD_SET_FRAME);

	return rc;
}

int get_refresh_rate(struct sde_connector *sde_conn)
{
	int reg_2f;
	int reg_6d[2] = { 0 };
	int i, index = 0;

	if (!nt_panel)
		return -ENODEV;

	if (nt_recv(sde_conn, DSI_CMD_GET_REG2F) || sde_conn->rx_len < 1) {
		SDE_ERROR("read refresh rate failed: 2f\n");
		return -1;
	}
	reg_2f = sde_conn->cmd_rx_buf[0];

	if (reg_2f != 0x00 && reg_2f != 0x01) {
		if (nt_recv(sde_conn, DSI_CMD_GET_REG6D)) {
			SDE_ERROR("read refresh rate failed: 6d\n");
			return -1;
		}
		for (i = 0; i < sde_conn->rx_len && i < 2; i++)
			reg_6d[i] = sde_conn->cmd_rx_buf[i];
	}

	switch (reg_2f) {
	case 0x00:
		index = 16;
		break;
	case 0x01:
		index = 16;
		break;
	case 0x30:
		if (reg_6d[1]) {
			switch (reg_6d[0]) {
			case 0x02:
				index = 0;
				break;
			case 0x04:
				index = 1;
				break;
			case 0x05:
				index = 2;
				break;
			default:
				index = -1;
				SDE_ERROR("unknown 6d value: %d\n", reg_6d[0]);
				break;
			}
		} else {
			switch (reg_6d[0]) {
			case 0x00:
				index = 7;
				break;
			case 0x06:
				index = 8;
				break;
			case 0x03:
				index = 9;
				break;
			case 0x07:
				index = 10;
				break;
			case 0x05:
				index = 11;
				break;
			default:
				index = -1;
				SDE_ERROR("unknown 6d value: %d\n", reg_6d[0]);
				break;
			}
		}
		break;
	default:
		SDE_ERROR("invalid data\n");
		index = -1;
		break;
	}

	return index;
}
