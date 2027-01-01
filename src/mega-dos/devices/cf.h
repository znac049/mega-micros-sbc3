/* 
MIT License

Copyright (c) 2026 Bob Green

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

#pragma once

#include <ctype.h>

#define cf_base	((volatile uint8_t *) 0xae0000)

#define cf_reg_data			    ((volatile uint16_t *) cf_base)
#define cf_reg_data_byte	    ((volatile uint8_t *)  cf_base)
#define cf_reg_feature			((volatile uint8_t *)  cf_base+2)
#define cf_reg_error			((volatile uint8_t *)  cf_base+2)
#define cf_reg_sector_count	    ((volatile uint8_t *)  cf_base+4)
#define cf_reg_sector_num		((volatile uint8_t *)  cf_base+6)
#define cf_reg_lba0				((volatile uint8_t *)  cf_base+6)
#define cf_reg_cyl_low			((volatile uint8_t *)  cf_base+8)
#define cf_reg_lba1				((volatile uint8_t *)  cf_base+8)
#define cf_reg_cyl_high		    ((volatile uint8_t *)  cf_base+10)
#define cf_reg_lba2  		    ((volatile uint8_t *)  cf_base+10)
#define cf_reg_drive_head		((volatile uint8_t *)  cf_base+12)
#define cf_reg_lba3				((volatile uint8_t *)  cf_base+12)
#define cf_reg_status			((volatile uint8_t *)  cf_base+14)
#define cf_reg_command			((volatile uint8_t *)  cf_base+14)

#define cf_reg_dev_ctrl         ((volatile uint8_t *)  cf_base+0x1c)  // write
#define cf_reg_alt_status       ((volatile uint8_t *)  cf_base+0x1c)  // read


#define CF_CMD_READ_SECTORS	    0x20
#define CF_CMD_WRITE_SECTORS	0x30
#define CF_CMD_IDENTIFY	        0xEC
#define CF_CMD_SET_FEATURE	    0xEF
#define CF_CMD_STANDBY_IMMEDIATE 0xE0

#define CF_FEATURE_8BIT         0x01    // enable 8-bit data transfers
#define CF_FEATURE_16BIT        0x81    // disable them: back to 16-bit

#define CF_WORDS_PER_SECTOR     (CF_SECTOR_SIZE / 2)

#define CF_ST_ERROR		        0x01
#define CF_ST_CORR				0x04
#define CF_ST_DRQ	    		0x08
#define CF_ST_DSC				0x10
#define CF_ST_DWF				0x20
#define CF_ST_RDY				0x40
#define CF_ST_BUSY		        0x80

#define CF_CTRL_NIEN            0x02    // 1 = INTRQ disabled
#define CF_CTRL_SRST            0x04    // software reset


#define CF_DRIVE_MASTER			0
#define CF_DRIVE_SLAVE			1

#define CF_SECTOR_SIZE			512
#define CF_MAX_SECTORS			256     // the most one command can read

#define CF_DELAY(x)		{ for (int delay = 0; delay < (x); delay++) { __asm volatile(""); } }
/* At least 400nS: each CF register read is one full bus cycle */
#define CF_DELAY_400NS()	{ for (int i_ = 0; i_ < 5; i_++) { (void)*cf_reg_status; } }
// Polls of the status register before giving up on DRQ
#define CF_DRQ_TIMEOUT          1000000

#define CF_WAIT_FOR_DATA()	{ while (!((*cf_reg_status) & CF_ST_DRQ)) { } }

struct cf_info {
	uint16_t signature;
	uint16_t num_cylinders;
	uint16_t reserved1;
	uint16_t num_heads;
	uint32_t obsolete1;
	uint16_t sectors_per_track;
	uint32_t sectors_per_card;
	uint16_t obsolete2;
	char serial_num[20];
	uint32_t obsolete3;
	uint16_t num_ecc_bytes;
	char firmware_revision[8];
	char model_number[40];
	uint16_t max_multiple_sectors;
	uint16_t reserved2;
	uint16_t capabilities;
	uint16_t reserved3;
	uint16_t unused1;
	uint16_t obsolete4;
	uint16_t field_validity;
	uint16_t current_num_cylinders;
	uint16_t current_num_heads;
	uint16_t current_sectors_per_track;
	uint32_t current_capacity_in_sectors;
};

typedef struct cf_info cf_info_t;

int _cf_wait_busy(void);
void _cf_wait_data(void);
// What cf_card_state() sees in a drive position
typedef enum {
    CF_CARD_ABSENT,         // nothing there
    CF_CARD_BUSY,           // a card, still starting up (or busy)
    CF_CARD_READY,          // a card, ready for commands
} cf_card_state_t;

int cf_init(void);
int cf_setup_drive(uint8_t drive_num);
cf_card_state_t cf_card_state(uint8_t drive_num);
cf_card_state_t cf_device_state(uint8_t device);    // at a bus position: 0 master, 1 slave
void cf_set_bus_device(uint8_t drive_num, uint8_t device);
uint8_t cf_bus_device(uint8_t drive_num);
bool_t cf_wait_card_ready(uint8_t drive_num, uint32_t timeout_ms);
int cf_standby(uint8_t drive_num);
int cf_read(uint8_t drive_num, uint32_t sector, uint8_t *buffer);
int cf_read_sectors(uint8_t drive_num, uint32_t sector, uint32_t count, uint8_t *buffer);
int cf_write(uint8_t drive_num, uint32_t sector, const uint8_t *buffer);
int cf_identify(uint8_t drive_num, cf_info_t *info);
uint8_t cf_drive_ready(uint8_t drive_num);
