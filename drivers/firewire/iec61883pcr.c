// SPDX-License-Identifier: GPL-2.0-only
//
// configfs.c - userspace interface to control subunit function for unit.
//
// Copyright (c) 2026 Takashi Sakamoto

#include <linux/module.h>
#include <linux/configfs.h>
#include <linux/firewire.h>

#include "ieee1212_module.h"

MODULE_DESCRIPTION("IEC 61883 PCR service and supplemental AV/C commands");
MODULE_AUTHOR("Takashi Sakamoto <o-takashi@sakamocchi.jp>");
MODULE_LICENSE("GPL v2");

//
// Layout in configfs.
//
// root
// - "function_unit"
//     - "unit0"
//     - "unit1"
//     - ...
// - "module_hiearchy"
//     - "node0"
//         - "unit0" (->../function_unit/unit0)
//         - "unit1"
//         - ...
//    - "node1"
//    - ...
//

#include <linux/module.h>
#include <linux/configfs.h>

// Root.
static const struct config_item_type configfs_root_type = {
	.ct_owner = THIS_MODULE,
};

static struct configfs_subsystem configfs_root;

// Function unit group.
static const struct config_item_type function_unit_group_type = {
	.ct_owner = THIS_MODULE,
};

static struct config_group function_unit_group;

// Unit.
struct iec61883pcr_unit {
	struct config_item item;
};

struct iec61883pcr_unit_group {
	struct config_group group;
};

static void unit_release_item(struct config_item *item)
{
	struct iec61883pcr_unit *unit = container_of(item, typeof(*unit), item);

	kfree(unit);
}

static const struct configfs_item_operations unit_item_ops = {
	.release = unit_release_item,
};

static const struct config_item_type unit_item_type = {
	.ct_owner = THIS_MODULE,
	.ct_item_ops = &unit_item_ops,
};

static struct config_item *unit_make_item(struct config_group *group, const char *name)
{
	struct iec61883pcr_unit *unit = kzalloc_obj(*unit);

	if (!unit)
		return NULL;

	config_item_init_type_name(&unit->item, name, &unit_item_type);

	return &unit->item;
}

static void unit_drop_item(struct config_group *group, struct config_item *item)
{
}

static const struct configfs_group_operations unit_group_ops = {
	.make_item = unit_make_item,
	.drop_item = unit_drop_item,
};

static const struct config_item_type unit_group_type = {
	.ct_owner = THIS_MODULE,
	.ct_group_ops = &unit_group_ops,
};

int iec61883pcr_add_unit(const char *name)
{
	struct iec61883pcr_unit_group *unit_group = kzalloc_obj(*unit_group);

	if (!unit_group)
		return -ENOMEM;

	config_group_init_type_name(&unit_group->group, "unit0", &unit_group_type);

	return configfs_register_group(&function_unit_group, &unit_group->group);
}
EXPORT_SYMBOL_GPL(iec61883pcr_add_unit);

void iec61883pcr_remove_unit(void)
{
}
EXPORT_SYMBOL_GPL(iec61883pcr_remove_unit);

// Module hierachy (= node group).
static const struct config_item_type module_hierachy_group_type = {
	.ct_owner = THIS_MODULE,
};

static struct config_group module_hierachy_group;

// Node.
struct iec61883pcr_node {
	struct config_group group;
};

static int node_allow_unit_link(struct config_item *src, struct config_item *target)
{
	if (target->ci_type != &unit_item_type)
		return -EINVAL;

	return 0;
}

static void node_drop_unit_link(struct config_item *src, struct config_item *target)
{
}

static const struct configfs_item_operations node_item_ops = {
	.allow_link = node_allow_unit_link,
	.drop_link = node_drop_unit_link,
};

static const struct config_item_type node_group_type = {
	.ct_owner = THIS_MODULE,
	.ct_item_ops = &node_item_ops,
};

static int build_units(struct device *dev, const __be32 *image, size_t length)
{
	size_t offset = 1 + ieee1212_config_rom_get_bus_info_length(image[0]);

	if (offset >= length)
		return 0;

	size_t root_end = offset + 1 + ieee1212_config_rom_get_block_length(image[offset]);
	while (++offset < root_end) {
		int key = (be32_to_cpu(image[offset]) & 0xff000000) >> 24;
		if (key != (CSR_DIRECTORY | CSR_UNIT))
			continue;

		int value = (be32_to_cpu(image[offset]) & 0x00ffffff);
		u16 crc = ieee1212_config_rom_get_block_crc(image[offset + value]);

		dev_warn(dev, "0x%04x", crc);
	}

	return 0;
}

static int ieee1212_node_probe(struct auxiliary_device *adev, const struct auxiliary_device_id *id)
{
	struct ieee1212_node_device *ieee1212_node = to_ieee1212_node_device(adev);

	char *name __free(kfree) = kasprintf(GFP_KERNEL, "node%u", adev->id);
	if (!name)
		return -ENOMEM;

	struct iec61883pcr_node *node __free(kfree) = kzalloc_obj(*node);
	if (!node)
		return -ENOMEM;

	config_group_init_type_name(&node->group, name, &node_group_type);

	int err = configfs_register_group(&module_hierachy_group, &node->group);
	if (err < 0)
		return err;

	auxiliary_set_drvdata(adev, no_free_ptr(node));

	scoped_guard(mutex, &ieee1212_node->config_rom.mutex) {
		int err = build_units(&ieee1212_node->device.dev, ieee1212_node->config_rom.image,
				      ieee1212_node->config_rom.length);
	}

	return 0;
}

static void ieee1212_node_remove(struct auxiliary_device *adev)
{
	struct ieee1212_node_device *ieee1212_node = to_ieee1212_node_device(adev);
	struct iec61883pcr_node *node = auxiliary_get_drvdata(adev);

	configfs_unregister_group(&node->group);
}

static void ieee1212_node_alter(struct ieee1212_node_device *ieee1212_node)
{
	scoped_guard(mutex, &ieee1212_node->config_rom.mutex) {
		int err = build_units(&ieee1212_node->device.dev, ieee1212_node->config_rom.image,
				      ieee1212_node->config_rom.length);
	}
}

static const struct auxiliary_device_id ieee1212_node_id_table[] = {
	{ .name = IEEE1212_MODULE_BUS_NAME "." IEEE1212_MODULE_NODE_NAME },
	{},
};
MODULE_DEVICE_TABLE(auxiliary, ieee1212_node_id_table);

static struct ieee1212_node_driver ieee1212_node_driver = {
	.driver = {
		.name = "iec61883pcr",
		.id_table = ieee1212_node_id_table,
		.probe = ieee1212_node_probe,
		.remove = ieee1212_node_remove,
	},
	.alter = ieee1212_node_alter,
};

static int __init iec61883pcr_init(void)
{
	config_group_init_type_name(&configfs_root.su_group, "iec61883pcr", &configfs_root_type);
	mutex_init(&configfs_root.su_mutex);

	config_group_init_type_name(&module_hierachy_group, "module_hierachy",
				    &module_hierachy_group_type);
	configfs_add_default_group(&module_hierachy_group, &configfs_root.su_group);

	config_group_init_type_name(&function_unit_group, "function_units",
				    &function_unit_group_type);
	configfs_add_default_group(&function_unit_group, &configfs_root.su_group);

	int err = configfs_register_subsystem(&configfs_root);
	if (err < 0)
		return err;

	err = auxiliary_driver_register(&ieee1212_node_driver.driver);
	if (err < 0) {
		configfs_unregister_subsystem(&configfs_root);
		return err;
	}

	return err;
}
module_init(iec61883pcr_init);

static void __exit iec61883pcr_exit(void)
{
	auxiliary_driver_unregister(&ieee1212_node_driver.driver);
	configfs_unregister_subsystem(&configfs_root);
}
module_exit(iec61883pcr_exit);
