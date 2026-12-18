# Makefile for the focaltech touchscreen drivers.

obj-$(CONFIG_TOUCHSCREEN_FTS) += fts_tp.o

fts_tp-y += focaltech_core.o focaltech_ex_fun.o focaltech_ex_mode.o \
	focaltech_gesture.o focaltech_esdcheck.o focaltech_point_report_check.o \
	focaltech_flash.o focaltech_spi.o

fts_tp-$(CONFIG_TOUCHSCREEN_FTS_NT_TOUCHFEATURE) += focaltech_nt.o
ccflags-$(CONFIG_TOUCHSCREEN_FTS_NT_TOUCHFEATURE) += -I$(srctree)/techpack/touch/nothing
