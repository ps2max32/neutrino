# usmb2 on the tiny TCP/IP stack, over smap.irx and ministack.irx
# https://github.com/sahlberg/usmb2
USMB2_DIR ?= usmb2
SMB_IOMAN ?= 0
SMB_FHI   ?= 0

IOP_CFLAGS  += -mno-check-zero-division -I../smap/include -I../ministack/include \
	-I$(USMB2_DIR) -I$(USMB2_DIR)/z80 -DRS232_TPS=100 \
	-DUSMB2_FEATURE_TINY_TCP -DUSMB2_FEATURE_NTLM -DUSMB2_FEATURE_DIRECT_READ \
	-DUSMB2_FEATURE_WRITE -DUSMB2_FEATURE_STAT -DUSMB2_FEATURE_UNLINK

# SMB_STATS=1: timings of the reads in smb_fhi.irx, broadcast to UDP port 18194
ifeq ($(SMB_STATS),1)
  IOP_CFLAGS += -DUSMB2_STATS
endif

IOP_OBJS_COMMON = smb_conn.o ps2smap.o usmb2.o ntlm.o md4c.o md5.o hmac-md5.o \
	ps2iop-compat.o ip.o tcp.o

ifeq ($(SMB_IOMAN),1)
  IOP_CFLAGS += -DFEATURE_SMB_IOMAN
  IOP_OBJS = smb_ioman.o $(IOP_OBJS_COMMON)
  IOP_OBJS_DIR = obj.smb_ioman/
  IOP_BIN = smb_ioman.irx
else ifeq ($(SMB_FHI),1)
  IOP_CFLAGS += -DFEATURE_SMB_FHI
  IOP_OBJS = smb_fhi.o $(IOP_OBJS_COMMON)
  IOP_EXPORTS = src/exports.ilb
  IOP_OBJS_DIR = obj.smb_fhi/
  IOP_BIN = smb_fhi.irx
endif

include ../Rules.make

$(IOP_OBJS_DIR)%.o: $(USMB2_DIR)/%.c
	$(DIR_GUARD)
	$(IOP_C_COMPILE) -c $< -o $@

$(IOP_OBJS_DIR)%.o: $(USMB2_DIR)/z80/%.c
	$(DIR_GUARD)
	$(IOP_C_COMPILE) -c $< -o $@
