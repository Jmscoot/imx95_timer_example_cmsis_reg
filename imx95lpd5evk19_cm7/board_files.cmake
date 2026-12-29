
# Copyright 2026 NXP
#
# SPDX-License-Identifier: BSD-3-Clause

mcux_add_configuration(
    CC "-DSDK_DEBUGCONSOLE=1"
    CX "-DSDK_DEBUGCONSOLE=1"
)


mcux_add_source(
    SOURCES imx95lpd5evk19/board.c
            imx95lpd5evk19/board.h
)

mcux_add_include(
    INCLUDES imx95lpd5evk19
)

mcux_add_source(
    SOURCES imx95lpd5evk19/clock_config.c
            imx95lpd5evk19/clock_config.h
)

mcux_add_include(
    INCLUDES imx95lpd5evk19
)

mcux_add_source(
    SOURCES cm7/pin_mux.c
            cm7/pin_mux.h
)

mcux_add_include(
    INCLUDES cm7
)

mcux_add_source(
    SOURCES cm7/app.h
            cm7/hardware_init.c
)

mcux_add_include(
    INCLUDES cm7
)
