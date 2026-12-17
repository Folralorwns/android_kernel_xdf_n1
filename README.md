# android_kernel_xdf_n1

XDF-N1（KNC G128）平板的 Linux 4.14 内核源码，用来替换原厂 4.14.141 内核。

- 平台：MediaTek MT6771（平板型号 MT8183，丝印 MT8788），PMIC MT6358，充电 MT6370
- 内核版本：4.14.357-openela
- Root：SukiSU（builtin 分支，构建时拉取，hook 模式 `KSU_TAMPER_SYSCALL_TABLE`）
- 编译器：clang 11（AOSP clang-r383902b）+ aarch64-linux-gnu binutils
- 系统：原厂 Android 10（2.2.8），vendor 分区不需要改动

## 工作状态

| 部件 | 状态 | 说明 |
|---|---|---|
| 显示 | 正常 | DSI → IT6112 桥 → BOE TV127XUM 1600×2176；亮屏用原厂内核的 resume 序列重放 |
| 触摸 | 正常 | Himax HX83102J（i2c0 0x48），驱动编进内核 |
| WiFi / BT / GPS / FM | 正常 | gen3 WLAN 驱动编进内核；原厂 vendor 的 wmt_drv / wlan_drv_gen3 模块被 `kernel/module.c` 屏蔽 |
| 喇叭 | 正常 | 两颗 awinic aw87xxx 功放（i2c6 0x58 / 0x5b） |
| 充电 | 测试中 | ac_charger_current 4.5A，PD 最高 12V |
| 霍尔 | 正常 | `drivers/input/misc/xdf_hall.c` |
| Root | 正常 | SukiSU，Manager 显示的内核版本应为 35192 |

## 构建

需要 Linux（或 WSL 的 ext4 目录）。内核里有只差大小写的文件和软链接，不能在 Windows NTFS 目录里构建。

```bash
git clone https://github.com/Folralorwns/android_kernel_xdf_n1.git
cd android_kernel_xdf_n1

# 拉取 SukiSU（builtin 分支），并接入 drivers/kernelsu
curl -LSs "https://git.zako.shirkneko.top:20004/shirkneko/SukiSU/raw/branch/main/kernel/setup.sh" | bash -s builtin

export PATH=<clang-r383902b>/bin:$PATH
make ARCH=arm64 CC=clang CLANG_TRIPLE=aarch64-linux-gnu- CROSS_COMPILE=aarch64-linux-gnu- O=out xdf_n1_defconfig
make ARCH=arm64 CC=clang CLANG_TRIPLE=aarch64-linux-gnu- CROSS_COMPILE=aarch64-linux-gnu- O=out -j$(nproc) Image.gz-dtb
```

产物是 `out/arch/arm64/boot/Image.gz-dtb`（DTB 为 `mediatek/mt6771_g127`）。

SukiSU 的版本号来自它自己仓库的 git 提交数。必须保留 `KernelSU/.git`，并且用拥有该目录的用户构建；否则版本会变成 30000，Manager 会提示获取 root 失败。

## 打包和刷入

用原厂 2.2.8 的 boot.img 作为模板：保留 header、ramdisk 和 dtb 分区段，只替换 kernel 段，dtb 段的偏移要和原厂一致（LK 按固定偏移找 dtb）。

用 mtkclient 在 BROM 模式下刷：

```bash
python mtk.py w boot boot_new.img
python mtk.py reset
```

回退原厂：`python mtk.py w boot 2.2.8_boot.img`。

## 来源和致谢

- [fumorn/TALIH-PD1-Kernel](https://github.com/fumorn/TALIH-PD1-Kernel)：MT6771 4.14 移植的基础
- ubuntu-touch-unihertz-titan/kernel-alps-mt6771：MediaTek alps-mp-r0 BSP
- [openela/kernel-lts](https://github.com/openela/kernel-lts)：4.14.337 到 4.14.357 的 LTS 补丁
- [Teracube-Inc/kernel_teracube_one-4.4](https://github.com/Teracube-Inc/kernel_teracube_one-4.4)：gen3 WLAN 驱动
- [SukiSU](https://git.zako.shirkneko.top:20004/shirkneko/SukiSU)

## 许可证

GPL-2.0，见 `COPYING`。
