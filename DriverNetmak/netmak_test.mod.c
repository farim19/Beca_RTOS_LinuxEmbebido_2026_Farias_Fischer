#include <linux/module.h>
#include <linux/export-internal.h>
#include <linux/compiler.h>

MODULE_INFO(name, KBUILD_MODNAME);

__visible struct module __this_module
__section(".gnu.linkonce.this_module") = {
	.name = KBUILD_MODNAME,
	.init = init_module,
#ifdef CONFIG_MODULE_UNLOAD
	.exit = cleanup_module,
#endif
	.arch = MODULE_ARCH_INIT,
};



static const struct modversion_info ____versions[]
__used __section("__versions") = {
	{ 0xd6d46b9d, "usb_kill_urb" },
	{ 0xd6d46b9d, "usb_free_urb" },
	{ 0xcb8b6ec6, "kfree" },
	{ 0xe8213e80, "_printk" },
	{ 0x0819dba7, "usb_submit_urb" },
	{ 0xbd03ed67, "random_kmalloc_seed" },
	{ 0xfed1e3bc, "kmalloc_caches" },
	{ 0x70db3fe4, "__kmalloc_cache_noprof" },
	{ 0x0dba6eb8, "usb_alloc_urb" },
	{ 0xef4e4365, "usb_deregister" },
	{ 0xd272d446, "__fentry__" },
	{ 0xaba46e12, "usb_register_driver" },
	{ 0xd272d446, "__x86_return_thunk" },
	{ 0xba157484, "module_layout" },
};

static const u32 ____version_ext_crcs[]
__used __section("__version_ext_crcs") = {
	0xd6d46b9d,
	0xd6d46b9d,
	0xcb8b6ec6,
	0xe8213e80,
	0x0819dba7,
	0xbd03ed67,
	0xfed1e3bc,
	0x70db3fe4,
	0x0dba6eb8,
	0xef4e4365,
	0xd272d446,
	0xaba46e12,
	0xd272d446,
	0xba157484,
};
static const char ____version_ext_names[]
__used __section("__version_ext_names") =
	"usb_kill_urb\0"
	"usb_free_urb\0"
	"kfree\0"
	"_printk\0"
	"usb_submit_urb\0"
	"random_kmalloc_seed\0"
	"kmalloc_caches\0"
	"__kmalloc_cache_noprof\0"
	"usb_alloc_urb\0"
	"usb_deregister\0"
	"__fentry__\0"
	"usb_register_driver\0"
	"__x86_return_thunk\0"
	"module_layout\0"
;

MODULE_INFO(depends, "");

MODULE_ALIAS("usb:v0079p0006d*dc*dsc*dp*ic*isc*ip*in*");

MODULE_INFO(srcversion, "6A06A6D29B7B66C19B2F5B9");
