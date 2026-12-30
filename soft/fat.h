/* FAT32, reading only, with long names. CC0. */
#pragma once
#include "sd.h"
enum { FAT_NONE = 16, FAT_EXFAT, FAT_KIND, FAT_NOTFOUND, FAT_BROKEN, FAT_END };
const char *fatText(u error);                     /* also for the card's errors */
struct file { u first, size, dir; u at, cluster; u sector, offset; }; /* at, cluster: where the last reading ended (number in the chain); sector, offset: its entry in the folder (not for the root) */
u fatMount(void);
u fatFind(const char *path, struct file *f);      /* "ESLITE/Some long name.dat"; capitals do not matter. "" = the root */
u fatRead(struct file *f, u from, void *to, u bytes); /* any place and length; fast when "to" is a multiple of 4 and "from" of 512 */
u fatList(struct file *dir, u (*each)(void *, const char *name, const struct file *), void *with); /* until "each" returns something */
extern struct fatinfo { u ok, start, fat, data, clusters, per, root, type; } fat; /* sectors; per: sectors per cluster */
