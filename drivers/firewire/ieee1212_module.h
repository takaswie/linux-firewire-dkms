// SPDX-License-Identifier: GPL-2.0-or-later
//
// ieee1212_module.h - An abstraction layer for nodes located in a module defined by IEEE 1212.
//
// Copyright (c) 2026 Takashi Sakamoto

#include <linux/auxiliary_bus.h>
#include <linux/device-id/auxiliary.h>

#define IEEE1212_MODULE_BUS_NAME	"ieee1212_module"
#define IEEE1212_MODULE_NODE_NAME	"node"

#define IEEE1212_CONFIG_ROM_BUS_INFO_LENGTH_MASK	0xff000000
#define IEEE1212_CONFIG_ROM_BUS_INFO_LENGTH_SHIFT	24
#define IEEE1212_CONFIG_ROM_BUS_INFO_CRC_LENGTH_MASK	0x00ff0000
#define IEEE1212_CONFIG_ROM_BUS_INFO_CRC_LENGTH_SHIFT	16
#define IEEE1212_CONFIG_ROM_BUS_INFO_CRC_MASK		0x0000ffff
#define IEEE1212_CONFIG_ROM_BUS_INFO_CRC_SHIFT		0

static inline u8 ieee1212_config_rom_get_bus_info_length(__be32 quadlet)
{
	return (u8)((be32_to_cpu(quadlet) & IEEE1212_CONFIG_ROM_BUS_INFO_LENGTH_MASK) >> IEEE1212_CONFIG_ROM_BUS_INFO_LENGTH_SHIFT);
}

static inline u8 ieee1212_config_rom_get_bus_info_crcc_length(__be32 quadlet)
{
	return (u8)((be32_to_cpu(quadlet) & IEEE1212_CONFIG_ROM_BUS_INFO_CRC_LENGTH_MASK) >> IEEE1212_CONFIG_ROM_BUS_INFO_CRC_LENGTH_SHIFT);
}

static inline u16 ieee1212_config_rom_get_bus_info_crc(__be32 quadlet)
{
	return (u16)((be32_to_cpu(quadlet) & IEEE1212_CONFIG_ROM_BUS_INFO_CRC_MASK) >> IEEE1212_CONFIG_ROM_BUS_INFO_CRC_SHIFT);
}

#define IEEE1212_CONFIG_ROM_BLOCK_LENGTH_MASK	0xffff0000
#define IEEE1212_CONFIG_ROM_BLOCK_LENGTH_SHIFT	16
#define IEEE1212_CONFIG_ROM_BLOCK_CRC_MASK	0x0000ffff
#define IEEE1212_CONFIG_ROM_BLOCK_CRC_SHIFT	0

static inline u16 ieee1212_config_rom_get_block_length(__be32 quadlet)
{
	return (u16)((be32_to_cpu(quadlet) & IEEE1212_CONFIG_ROM_BLOCK_LENGTH_MASK) >> IEEE1212_CONFIG_ROM_BLOCK_LENGTH_SHIFT);
}

static inline u16 ieee1212_config_rom_get_block_crc(u32 quadlet)
{
	return (u16)((be32_to_cpu(quadlet) & IEEE1212_CONFIG_ROM_BLOCK_CRC_MASK) >> IEEE1212_CONFIG_ROM_BLOCK_CRC_SHIFT);
}

#define IEEE1212_CONFIG_ROM_LENGTH	1024

struct ieee1212_node_device {
	struct auxiliary_device device;

	struct {
		__be32 image[IEEE1212_CONFIG_ROM_LENGTH / sizeof(__be32)] __guarded_by(&mutex);
		unsigned int length __guarded_by(&mutex);
		// Out of specification, but just for our convenience.
		unsigned int generation __guarded_by(&mutex);
		struct mutex mutex;
	} config_rom;
};

static inline struct ieee1212_node_device *to_ieee1212_node_device(struct auxiliary_device *adev)
{
	return container_of(adev, struct ieee1212_node_device, device);
}

static inline void ieee1212_node_device_copy_config_rom(struct ieee1212_node_device *node,
	const u32 *image, unsigned int length, unsigned int generation)
{
	scoped_guard(mutex, &node->config_rom.mutex) {
		memcpy(node->config_rom.image, image, array_size(length, sizeof(*image)));
		node->config_rom.length = length;
		node->config_rom.generation = generation;
	}
}

static inline void __ieee1212_module_release_node(struct device *dev)
{
	struct auxiliary_device *adev = container_of(dev, typeof(*adev), dev);
	struct ieee1212_node_device *node = to_ieee1212_node_device(adev);

	kfree(node);
}

static inline void __devm_ieee1212_module_release_node(void *data)
{
	struct ieee1212_node_device *node = data;

	auxiliary_device_uninit(&node->device);
}

static inline struct ieee1212_node_device *devm_ieee1212_module_create_node(struct device *parent,
									    u32 index)
{
	struct ieee1212_node_device *node = kzalloc_obj(*node);

	if (!node)
		return ERR_PTR(-ENOMEM);

	node->device.name = IEEE1212_MODULE_NODE_NAME;
	node->device.id = index;
	node->device.dev.release = __ieee1212_module_release_node;
	node->device.dev.parent = parent;

	int ret = devm_add_action_or_reset(parent, __devm_ieee1212_module_release_node, node);
	if (ret < 0)
		return ERR_PTR(ret);

	return node;
}

static inline int ieee1212_module_register_node(struct ieee1212_node_device *node)
{
	int err;

	if ((err = auxiliary_device_init(&node->device)) < 0)
		return err;

	return __auxiliary_device_add(&node->device, IEEE1212_MODULE_BUS_NAME);
}

static inline void ieee1212_module_unregister_node(struct ieee1212_node_device *node)
{
	auxiliary_device_delete(&node->device);
}

struct ieee1212_node_driver {
	struct auxiliary_driver driver;
	void (*alter)(struct ieee1212_node_device *node);
};

static inline const struct ieee1212_node_driver *to_ieee1212_node_driver(const struct auxiliary_driver *adrv)
{
	return container_of_const(adrv, struct ieee1212_node_driver, driver);
}
