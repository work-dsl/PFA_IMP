/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : mtd.h
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2024-09-26
 * @brief     : MTD抽象层接口定义
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 定义MTD设备信息、擦除描述与读写擦除接口
 *
 *******************************************************************************
 */
#ifndef __MTD_H__
#define __MTD_H__

#ifdef __cplusplus
 extern "C" {
#endif /* __cplusplus */

/* Includes ------------------------------------------------------------------*/
#include <stdint.h>
#include <stddef.h>
#include "mtd_config.h"

#if MTD_SUPPORT_PARTITION
#include "my_list.h"
#endif

/* Exported define -----------------------------------------------------------*/
#define MTD_FAIL_ADDR_UNKNOWN               0xFFFFFFFFUL /**< 擦除失败地址未知 */

#define MTD_WRITEABLE		                0x400	/* Device is writeable */
#define MTD_BIT_WRITEABLE	                0x800	/* Single bits can be flipped */
#define MTD_NO_ERASE		                0x1000	/* No erase necessary */

/* Exported typedef ----------------------------------------------------------*/
struct mtd_info;

#if MTD_SUPPORT_OOB
/**
 * @brief OOB访问模式
 */
enum {
    MTD_OPS_PLACE_OOB = 0, /**< 按用户指定位置读写OOB */
    MTD_OPS_AUTO_OOB = 1,  /**< 按自动布局读写OOB */
    MTD_OPS_RAW = 2,       /**< 原始模式，不经过ECC */
};
#endif

#if MTD_SUPPORT_ECC_STATS
/**
 * @brief MTD设备ECC累计统计
 */
struct mtd_ecc_stats {
    uint32_t corrected; /**< 已纠正的位翻转次数 */
    uint32_t failed;    /**< 无法纠正的错误次数 */
    uint32_t badblocks; /**< 坏块数量 */
    uint32_t bbtblocks; /**< 坏块表占用块数 */
};

/**
 * @brief 单次读写请求的ECC统计
 */
struct mtd_req_stats {
    uint32_t uncorrectable_errors; /**< 本次请求中不可纠正错误数 */
    uint32_t corrected_bitflips;   /**< 本次请求中已纠正位翻转数 */
    uint32_t max_bitflips;         /**< 本次请求中单页最大位翻转数 */
};
#endif

#if MTD_SUPPORT_OOB
/**
 * @brief OOB读写操作参数
 */
struct mtd_oob_ops {
    uint32_t mode;       /**< OOB访问模式，见 MTD_OPS_* */
    size_t len;          /**< 主数据区请求长度 */
    size_t retlen;       /**< 主数据区实际完成长度 */
    size_t ooblen;       /**< OOB请求长度 */
    size_t oobretlen;    /**< OOB实际完成长度 */
    uint32_t ooboffs;    /**< OOB区内偏移 */
    uint8_t *datbuf;     /**< 主数据缓冲区，可为NULL表示只操作OOB */
    uint8_t *oobbuf;     /**< OOB缓冲区，可为NULL表示只操作主数据 */
#if MTD_SUPPORT_ECC_STATS
    struct mtd_req_stats *stats; /**< 本次请求ECC统计，可为NULL */
#endif
};
#endif

/**
 * @brief 擦除操作描述
 */
struct erase_info {
    mtd_addr_t addr;      /**< 擦除起始地址 */
    mtd_addr_t len;       /**< 擦除长度 */
    mtd_addr_t fail_addr; /**< 擦除失败地址，未知时为 MTD_FAIL_ADDR_UNKNOWN */
};

#if MTD_SUPPORT_PARTITION
/**
 * @brief MTD分区描述
 */
struct mtd_part {
    list_t node;       /**< 分区链表节点 */
    mtd_addr_t offset; /**< 相对父设备的起始偏移 */
    mtd_addr_t size;   /**< 分区大小 */
    uint32_t flags;    /**< 分区标志 */
};
#endif

/**
 * @brief MTD设备信息
 */
typedef struct mtd_info {
    const char *name;          /**< 设备名称 */
    uint8_t type;              /**< 设备类型 */
    uint32_t flags;            /**< 设备标志，见 MTD_WRITEABLE 等 */
    
    mtd_addr_t size;           /**< 设备总容量 */
    uint32_t erasesize;        /**< 擦除块大小 */
    uint32_t writesize;        /**< 最小写入单元 */
    uint8_t writesize_shift;   /**< writesize 为2的幂时的移位量 */
    
#if MTD_SUPPORT_OOB
    uint32_t oobsize;          /**< 每页OOB总大小 */
    uint32_t oobavail;         /**< 自动布局下可用OOB大小 */
#endif

#if MTD_SUPPORT_ECC_STATS
    uint32_t ecc_strength;     /**< ECC可纠正位数 */
    uint32_t bitflip_threshold;/**< 位翻转告警阈值 */
    struct mtd_ecc_stats ecc_stats; /**< ECC累计统计 */
#endif

    int (*_read)(struct mtd_info *mtd, mtd_addr_t from, size_t len, size_t *retlen, uint8_t *buf);           /**< 底层读 */
    int (*_write)(struct mtd_info *mtd, mtd_addr_t to, size_t len, size_t *retlen, const uint8_t *buf);     /**< 底层写 */
    int (*_erase)(struct mtd_info *mtd, struct erase_info *instr);                                          /**< 底层擦除 */

#if MTD_SUPPORT_OOB
    int (*_read_oob)(struct mtd_info *mtd, mtd_addr_t from, struct mtd_oob_ops *ops); /**< 底层OOB读 */
    int (*_write_oob)(struct mtd_info *mtd, mtd_addr_t to, struct mtd_oob_ops *ops);  /**< 底层OOB写 */
#endif

#if MTD_SUPPORT_NAND
    int (*block_isbad)(struct mtd_info *mtd, mtd_addr_t offs);   /**< 查询坏块 */
    int (*block_markbad)(struct mtd_info *mtd, mtd_addr_t offs); /**< 标记坏块 */
#endif

#if MTD_SUPPORT_PARTITION
    struct mtd_info *parent; /**< 父设备，主设备为NULL */
    struct mtd_part part;    /**< 本分区相对父设备的描述 */
#endif

    void *priv; /**< 驱动私有数据 */
} mtd_info_t;

/* Exported macro ------------------------------------------------------------*/

/* Exported variable prototypes ----------------------------------------------*/

/* Exported function prototypes ----------------------------------------------*/

#if MTD_SUPPORT_PARTITION
/**
 * @brief  沿分区链找到主MTD设备
 * @param  mtd
 * @retval 返回值
 */
static inline struct mtd_info *mtd_get_master(struct mtd_info *mtd)
{
    while (mtd->parent) {
        mtd = mtd->parent;
    }
    return mtd;
}

/**
 * @brief  将分区内偏移换算为主设备绝对偏移
 * @param  mtd
 * @param  ofs
 * @retval 返回值
 */
static inline mtd_addr_t mtd_get_master_ofs(struct mtd_info *mtd, mtd_addr_t ofs)
{
    while (mtd->parent) {
        ofs += mtd->part.offset;
        mtd = mtd->parent;
    }
    return ofs;
}
#endif

#if MTD_SUPPORT_OOB
/**
 * @brief  按OOB模式返回当前可用OOB长度
 * @param  mtd
 * @param  ops
 * @retval 返回值
 */
static inline uint32_t mtd_oobavail(struct mtd_info *mtd, struct mtd_oob_ops *ops)
{
    return ops->mode == MTD_OPS_AUTO_OOB ? mtd->oobavail : mtd->oobsize;
}

/**
 * @brief  将字节长度换算为写入单元个数
 * @param  sz
 * @param  mtd
 * @retval 返回值
 */
static inline uint32_t mtd_div_by_ws(mtd_addr_t sz, struct mtd_info *mtd)
{
    if (mtd->writesize_shift)
        return sz >> mtd->writesize_shift;
    return sz / mtd->writesize;
}
#endif

int mtd_erase(struct mtd_info *mtd, struct erase_info *instr);
int mtd_read(struct mtd_info *mtd, mtd_addr_t from, size_t len, size_t *retlen, uint8_t *buf);
int mtd_write(struct mtd_info *mtd, mtd_addr_t to, size_t len, size_t *retlen, const uint8_t *buf);

#if MTD_SUPPORT_OOB
int mtd_read_oob(struct mtd_info *mtd, mtd_addr_t from, struct mtd_oob_ops *ops);
int mtd_write_oob(struct mtd_info *mtd, mtd_addr_t to, struct mtd_oob_ops *ops);
#endif

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __MTD_H__ */

