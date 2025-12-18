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
	{ 0x70db3fe4, "__kmalloc_cache_noprof" },
	{ 0xdd6830c7, "sprintf" },
	{ 0xa61fd7aa, "__check_object_size" },
	{ 0x092a35a2, "_copy_to_user" },
	{ 0xcb8b6ec6, "kfree" },
	{ 0x90a48d82, "__ubsan_handle_out_of_bounds" },
	{ 0xf64ac983, "__copy_overflow" },
	{ 0xe8213e80, "_printk" },
	{ 0x1790826a, "init_task" },
	{ 0x535f4f5f, "hrtimer_init" },
	{ 0x5fa07cc0, "hrtimer_start_range_ns" },
	{ 0x82c6f73b, "proc_create" },
	{ 0x36a36ab1, "hrtimer_cancel" },
	{ 0x9487f592, "proc_remove" },
	{ 0xcde75db5, "find_vpid" },
	{ 0xacb1b50f, "kill_pid" },
	{ 0x5a844b26, "__x86_indirect_thunk_rax" },
	{ 0x49fc4616, "hrtimer_forward" },
	{ 0xd272d446, "__fentry__" },
	{ 0xd272d446, "__x86_return_thunk" },
	{ 0xbd03ed67, "random_kmalloc_seed" },
	{ 0xfed1e3bc, "kmalloc_caches" },
	{ 0xba157484, "module_layout" },
};

static const u32 ____version_ext_crcs[]
__used __section("__version_ext_crcs") = {
	0x70db3fe4,
	0xdd6830c7,
	0xa61fd7aa,
	0x092a35a2,
	0xcb8b6ec6,
	0x90a48d82,
	0xf64ac983,
	0xe8213e80,
	0x1790826a,
	0x535f4f5f,
	0x5fa07cc0,
	0x82c6f73b,
	0x36a36ab1,
	0x9487f592,
	0xcde75db5,
	0xacb1b50f,
	0x5a844b26,
	0x49fc4616,
	0xd272d446,
	0xd272d446,
	0xbd03ed67,
	0xfed1e3bc,
	0xba157484,
};
static const char ____version_ext_names[]
__used __section("__version_ext_names") =
	"__kmalloc_cache_noprof\0"
	"sprintf\0"
	"__check_object_size\0"
	"_copy_to_user\0"
	"kfree\0"
	"__ubsan_handle_out_of_bounds\0"
	"__copy_overflow\0"
	"_printk\0"
	"init_task\0"
	"hrtimer_init\0"
	"hrtimer_start_range_ns\0"
	"proc_create\0"
	"hrtimer_cancel\0"
	"proc_remove\0"
	"find_vpid\0"
	"kill_pid\0"
	"__x86_indirect_thunk_rax\0"
	"hrtimer_forward\0"
	"__fentry__\0"
	"__x86_return_thunk\0"
	"random_kmalloc_seed\0"
	"kmalloc_caches\0"
	"module_layout\0"
;

MODULE_INFO(depends, "");


MODULE_INFO(srcversion, "55136F66685D53187B2ADA5");
