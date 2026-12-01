/**
 * @file osal_cli.h
 * @brief OSAL command line interface registration abstraction
 */

/*
 * Copyright (c) 2024-2026 Cvitek Co., Ltd. All rights reserved.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#ifndef __OSAL_CLI_H__
#define __OSAL_CLI_H__

#if defined(OSAL_BACKEND_RTT)
#include <finsh.h>
#define OSAL_CLI_CMD_REGISTER(func, name, help) \
	MSH_CMD_EXPORT_ALIAS(func, name, help)
#elif defined(OSAL_BACKEND_ALIOS)
#include <aos/cli.h>
#define OSAL_CLI_CMD_REGISTER(func, name, help) \
	ALIOS_CLI_CMD_REGISTER(func, name, help)
#else
#define OSAL_CLI_CMD_REGISTER(func, name, help)
#endif

#endif /* __OSAL_CLI_H__ */
