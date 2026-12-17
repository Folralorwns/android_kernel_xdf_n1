ccflags-y += -I$(srctree)/drivers/input/touchscreen/mediatek/
ccflags-y += -I$(srctree)/drivers/input/touchscreen/mediatek/hxchipset/
ccflags-y += -I$(srctree)/drivers/misc/mediatek/i2c/$(MTK_PLATFORM)/
ccflags-y += -DCONFIG_TOUCHSCREEN_HIMAX_INCELL=1 -DCONFIG_TOUCHSCREEN_HIMAX_DEBUG=1 -DCONFIG_TOUCHSCREEN_HIMAX_INSPECT=1 -DCONFIG_TOUCHSCREEN_HIMAX_COMMON=1 -DCONFIG_TOUCHSCREEN_HIMAX_IC_HX83102=1

himax_mmi-objs := himax_common.o himax_platform.o himax_debug.o himax_inspection.o himax_ic_HX83102.o himax_ic_incell_core.o
obj-$(CONFIG_TOUCHSCREEN_HIMAX_I2C_HX83102) += himax_mmi.o
