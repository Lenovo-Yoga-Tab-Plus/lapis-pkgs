// SPDX-License-Identifier: BSD-3-Clause

#include <errno.h>
#include <fcntl.h>
#include <linux/netlink.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t g_stop;

static void on_stop_signal(int sig)
{
	(void)sig;
	g_stop = 1;
}

#include "MinkCom.h"
#include "object.h"
#include <qcbor/qcbor_decode.h>
#include <qcbor/qcbor_encode.h>

#define CQSEEComCompatAppLoader_UID		122

#define IClientEnv_OP_open			0

#define IQSEEComCompatAppLoader_OP_loadFromBuffer	1
#define IQSEEComCompatAppLoader_OP_lookupTA		2

#define IQSEEComCompat_OP_sendRequest		0
#define IQSEEComCompat_OP_unload		2

#define EI_CLASS_ELF64				2

#define GF_REQ_LEN				128
#define GF_RSP_LEN				64
#define GF_MAX_CMDS				32

/* The caller passes one end of a private socketpair, never a named endpoint. */
static int challenge_channel_valid(void)
{
	int type;
	socklen_t len = sizeof(type);
	struct sockaddr_storage peer;

	if (getsockopt(3, SOL_SOCKET, SO_TYPE, &type, &len) ||
	    type != SOCK_SEQPACKET)
		return 0;
	len = sizeof(peer);
	return !getpeername(3, (struct sockaddr *)&peer, &len) &&
	       peer.ss_family == AF_UNIX;
}

static int handoff_challenge(const unsigned char challenge[8])
{
	struct pollfd p = { .fd = 3, .events = POLLIN };
	unsigned char reply;

	if (send(3, challenge, 8, MSG_NOSIGNAL | MSG_DONTWAIT) != 8 ||
	    poll(&p, 1, 15000) != 1 || !(p.revents & POLLIN))
		return -1;
	/* Only cancellation is implemented until a trusted provider is wired. */
	return recv(3, &reply, 1, MSG_TRUNC | MSG_DONTWAIT) == 1 && reply == 'C' ? 0 : -1;
}

struct gf_cmd {
	uint32_t op;
	uint32_t cmd;
	uint32_t len;
	unsigned char payload[4096];
	size_t payload_len;
	int use_km;
	int use_hat;
	int use_save;	/* cmd 1012: persist enrolled template (fid, index) */
	int use_auth;	/* cmd 1010: authenticate (gid, 64-bit operation id) */
	int use_group;	/* cmd 1014: set active group (gid) */
	int use_remove;	/* cmd 1013: remove template (gid, index; 0=all) */
	const char *model_packet;
	const char *data_file;
};

static int client_env_open(Object clientEnv, uint32_t uid, Object *obj)
{
	ObjectArg a[2];
	int32_t r;

	memset(a, 0, sizeof(a));
	a[0].b.ptr = &uid;
	a[0].b.size = sizeof(uid);
	a[1].o = Object_NULL;

	r = Object_invoke(clientEnv, IClientEnv_OP_open, a,
			  ObjectCounts_pack(1, 0, 0, 1));
	*obj = a[1].o;

	return r;
}

static int compat_lookup_ta(Object loader, const char *name, Object *app)
{
	ObjectArg a[3];
	uint32_t arch = 0;
	int32_t r;

	memset(a, 0, sizeof(a));
	a[0].bi.ptr = name;
	a[0].bi.size = strlen(name);
	a[1].b.ptr = &arch;
	a[1].b.size = sizeof(arch);
	a[2].o = Object_NULL;

	r = Object_invoke(loader, IQSEEComCompatAppLoader_OP_lookupTA, a,
			  ObjectCounts_pack(1, 1, 0, 1));
	*app = a[2].o;
	printf("gf_probe: lookupTA('%s') result=%d arch=%u\n", name, r, arch);

	return r;
}

static int compat_load_from_buffer(Object loader, const void *buf, size_t len,
				   const char *name, char *dist, size_t dist_sz,
				   size_t *dist_lenout, Object *app)
{
	ObjectArg a[4];
	int32_t r;

	memset(a, 0, sizeof(a));
	a[0].bi.ptr = buf;
	a[0].bi.size = len;
	a[1].bi.ptr = name;
	a[1].bi.size = strlen(name);
	a[2].b.ptr = dist;
	a[2].b.size = dist_sz;
	a[3].o = Object_NULL;

	r = Object_invoke(loader, IQSEEComCompatAppLoader_OP_loadFromBuffer, a,
			  ObjectCounts_pack(2, 1, 0, 1));
	*dist_lenout = a[2].b.size;
	*app = a[3].o;

	return r;
}

static int compat_send_request(Object app, void *req, size_t req_len,
			       void *rsp, size_t rsp_len, void *offsets,
			       size_t offsets_len, uint32_t is64,
			       void *req_out, size_t *req_out_len,
			       void *rsp_out, size_t *rsp_out_len,
			       Object smo1)
{
	ObjectArg a[10];
	uint32_t is64_val = is64;
	int32_t r;

	memset(a, 0, sizeof(a));
	a[0].bi.ptr = req;
	a[0].bi.size = req_len;
	a[1].bi.ptr = rsp;
	a[1].bi.size = rsp_len;
	a[2].bi.ptr = offsets;
	a[2].bi.size = offsets_len;
	a[3].bi.ptr = &is64_val;
	a[3].bi.size = sizeof(is64_val);
	a[4].b.ptr = req_out;
	a[4].b.size = req_len;
	a[5].b.ptr = rsp_out;
	a[5].b.size = rsp_len;
	a[6].o = smo1;
	a[7].o = Object_NULL;
	a[8].o = Object_NULL;
	a[9].o = Object_NULL;

	r = Object_invoke(app, IQSEEComCompat_OP_sendRequest, a,
			  ObjectCounts_pack(4, 2, 4, 0));
	*req_out_len = a[4].b.size;
	*rsp_out_len = a[5].b.size;

	return r;
}

static int compat_unload(Object app)
{
	return Object_invoke(app, IQSEEComCompat_OP_unload, NULL,
			     ObjectCounts_pack(0, 0, 0, 0));
}

static void scrub_mem(void *p, size_t n)
{
	volatile unsigned char *v = p;

	while (n--)
		*v++ = 0;
}

static unsigned char *read_file(const char *path, size_t *len)
{
	unsigned char *buf;
	off_t sz;
	ssize_t n;
	int fd;

	fd = open(path, O_RDONLY);
	if (fd < 0) {
		fprintf(stderr, "open(%s) failed: %s\n", path, strerror(errno));
		return NULL;
	}

	sz = lseek(fd, 0, SEEK_END);
	if (sz < 0 || lseek(fd, 0, SEEK_SET) < 0) {
		fprintf(stderr, "lseek(%s) failed: %s\n", path,
			strerror(errno));
		close(fd);
		return NULL;
	}
	*len = (size_t)sz;

	buf = malloc(*len ? *len : 1);
	if (!buf) {
		fprintf(stderr, "malloc(%zu) failed\n", *len);
		close(fd);
		return NULL;
	}

	n = read(fd, buf, *len);
	close(fd);
	if (n != (ssize_t)*len) {
		fprintf(stderr, "read(%s) returned %zd of %zu\n", path, n,
			*len);
		free(buf);
		return NULL;
	}

	return buf;
}

static int stream_file(const char *path, void *dst, uint32_t len)
{
	FILE *fp = fopen(path, "rb");
	int ok = fp && fread(dst, 1, len, fp) == len &&
		 fgetc(fp) == EOF && !ferror(fp);

	if (fp)
		fclose(fp);
	return ok ? 0 : -1;
}

static int image_is64(const char *path)
{
	unsigned char hdr[5];
	ssize_t n;
	int fd;

	fd = open(path, O_RDONLY);
	if (fd < 0) {
		fprintf(stderr, "open(%s) failed: %s\n", path, strerror(errno));
		return 0;
	}
	n = read(fd, hdr, sizeof(hdr));
	close(fd);
	if (n != (ssize_t)sizeof(hdr)) {
		fprintf(stderr, "read(%s) returned %zd of %zu\n", path, n,
			sizeof(hdr));
		return 0;
	}

	printf("gf_probe: image EI_CLASS byte[4]=%u is64=%d\n", hdr[4],
	       hdr[4] == EI_CLASS_ELF64 ? 1 : 0);

	return hdr[4] == EI_CLASS_ELF64 ? 1 : 0;
}

static int hex_to_bytes(const char *hex, unsigned char *out, size_t max,
			size_t *out_len)
{
	size_t n = 0;
	const char *p = hex;

	while (*p && n < max) {
		unsigned int v;
		int hi, lo;

		while (*p == ' ' || *p == ':' || *p == ',')
			p++;
		if (!*p)
			break;
		hi = *p ? *p++ : -1;
		lo = *p ? *p++ : -1;
		if (hi < 0 || lo < 0)
			return -1;
		hi = (hi >= '0' && hi <= '9') ? hi - '0' :
		     (hi >= 'a' && hi <= 'f') ? hi - 'a' + 10 :
		     (hi >= 'A' && hi <= 'F') ? hi - 'A' + 10 : -1;
		lo = (lo >= '0' && lo <= '9') ? lo - '0' :
		     (lo >= 'a' && lo <= 'f') ? lo - 'a' + 10 :
		     (lo >= 'A' && lo <= 'F') ? lo - 'A' + 10 : -1;
		if (hi < 0 || lo < 0)
			return -1;
		v = (unsigned int)((hi << 4) | lo);
		out[n++] = (unsigned char)v;
	}
	*out_len = n;

	return 0;
}

static void hex_dump(const char *tag, const void *buf, size_t len, size_t max)
{
	const unsigned char *p = buf;
	size_t i, n = len < max ? len : max;

	printf("gf_probe: %s (%zu bytes, showing %zu):", tag, len, n);
	for (i = 0; i < n; i++)
		printf("%s%02x", (i % 16) ? " " : (i ? "\n  " : " "), p[i]);
	printf("\n");
}

static uint64_t ms_since_midnight(void)
{
	struct timeval tv;
	struct tm tm;
	time_t t;

	gettimeofday(&tv, NULL);
	t = tv.tv_sec;
	localtime_r(&t, &tm);

	return (uint64_t)((tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec) *
			  1000 + tv.tv_usec / 1000);
}

static void put_u32(unsigned char *p, uint32_t v)
{
	p[0] = (unsigned char)(v & 0xff);
	p[1] = (unsigned char)((v >> 8) & 0xff);
	p[2] = (unsigned char)((v >> 16) & 0xff);
	p[3] = (unsigned char)((v >> 24) & 0xff);
}

static void put_u64(unsigned char *p, uint64_t v)
{
	put_u32(p, (uint32_t)(v & 0xffffffffu));
	put_u32(p + 4, (uint32_t)(v >> 32));
}

static uint32_t get_u32(const unsigned char *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
	       ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t get_u64(const unsigned char *p)
{
	return (uint64_t)get_u32(p) | ((uint64_t)get_u32(p + 4) << 32);
}

#define GF_DEV_PATH		"/dev/goodix_fp"
#define GF_NETLINK_PROTO	25
#define GF_IRQ_EVENT_LEN	0xd030
#define GF_IRQ_PENDING		1064
#define GF_ERROR_NOT_MATCH	1006
#define GF_ERROR_DUPLICATE_FP	1013
#define GF_ERROR_ALGO_FAKE	1119

#define GF_IOC_MAGIC		'g'
#define GF_IOC_INIT		_IOR(GF_IOC_MAGIC, 0, unsigned char)
#define GF_IOC_RESET		_IO(GF_IOC_MAGIC, 2)
#define GF_IOC_ENABLE_IRQ	_IO(GF_IOC_MAGIC, 3)
#define GF_IOC_DISABLE_IRQ	_IO(GF_IOC_MAGIC, 4)
#define GF_IOC_ENABLE_SPI_CLK	_IOW(GF_IOC_MAGIC, 5, uint32_t)
#define GF_IOC_ENABLE_POWER	_IO(GF_IOC_MAGIC, 7)
#define GF_IOC_DISABLE_POWER	_IO(GF_IOC_MAGIC, 8)

struct gf_irq_state {
	Object app;
	Object rootEnv;
	uint32_t is64;
	uint32_t token;
	uint32_t mem_size;
	int gf_fd;
	int auto_save;
	int wait_auth;
	int done;
};

static int gf_dev_open(void)
{
	int fd;
	unsigned char proto = 0;

	fd = open(GF_DEV_PATH, O_RDWR);
	if (fd < 0) {
		fprintf(stderr, "gf_probe: open %s: %s\n", GF_DEV_PATH,
			strerror(errno));
		return -1;
	}
	printf("gf_probe: opened %s (sensor powered, held in reset)\n",
	       GF_DEV_PATH);

	printf("gf_probe: ENABLE_POWER rc=%d\n",
	       ioctl(fd, GF_IOC_ENABLE_POWER));
	if (!ioctl(fd, GF_IOC_INIT, &proto))
		printf("gf_probe: GF_IOC_INIT netlink_proto=%u\n", proto);
	else
		printf("gf_probe: GF_IOC_INIT failed: %s\n", strerror(errno));

	printf("gf_probe: RESET rc=%d\n", ioctl(fd, GF_IOC_RESET));
	printf("gf_probe: ENABLE_SPI_CLK rc=%d\n",
	       ioctl(fd, GF_IOC_ENABLE_SPI_CLK, 0));

	return fd;
}

static int gf_nl_register(void)
{
	struct sockaddr_nl local;
	struct sockaddr_nl dst;
	struct {
		struct nlmsghdr nlh;
		unsigned char data[16];
	} msg;
	int fd;
	ssize_t n;

	fd = socket(AF_NETLINK, SOCK_RAW, GF_NETLINK_PROTO);
	if (fd < 0) {
		fprintf(stderr, "gf_probe: netlink socket: %s\n",
			strerror(errno));
		return -1;
	}

	memset(&local, 0, sizeof(local));
	local.nl_family = AF_NETLINK;
	local.nl_pid = (uint32_t)getpid();
	if (bind(fd, (struct sockaddr *)&local, sizeof(local))) {
		fprintf(stderr, "gf_probe: netlink bind: %s\n",
			strerror(errno));
		close(fd);
		return -1;
	}

	memset(&msg, 0, sizeof(msg));
	msg.nlh.nlmsg_len = NLMSG_LENGTH(sizeof(msg.data));
	msg.nlh.nlmsg_pid = (uint32_t)getpid();

	memset(&dst, 0, sizeof(dst));
	dst.nl_family = AF_NETLINK;
	dst.nl_pid = 0;

	n = sendto(fd, &msg, msg.nlh.nlmsg_len, 0,
		   (struct sockaddr *)&dst, sizeof(dst));
	if (n < 0) {
		fprintf(stderr, "gf_probe: netlink register: %s\n",
			strerror(errno));
		close(fd);
		return -1;
	}
	printf("gf_probe: netlink proto %u registered pid=%u\n",
	       GF_NETLINK_PROTO, (unsigned)getpid());

	return fd;
}

static int ta_send_mem(struct gf_irq_state *s, uint32_t op, uint32_t cmd,
		       void *buf, uint32_t len, uint32_t *ta_status,
		       uint32_t *ta_ret)
{
	size_t data_size = ((((size_t)len + 15) & ~(size_t)15) + 0x60) &
			   ~(size_t)0x3f;
	unsigned char req[GF_REQ_LEN];
	unsigned char rsp[GF_RSP_LEN];
	unsigned char req_out[GF_REQ_LEN];
	unsigned char rsp_out[GF_RSP_LEN];
	size_t req_out_len = 0, rsp_out_len = 0;
	uint32_t offsets[1] = { 0 };
	Object memObj = Object_NULL;
	void *mem_addr = NULL;
	size_t mem_size = 0;
	int32_t r;

	r = MinkCom_getMemoryObject(s->rootEnv,
				    s->mem_size ? s->mem_size : data_size,
				    &memObj);
	if (r || Object_isNull(memObj)) {
		fprintf(stderr, "gf_probe: irq memobj(%zu) failed r=%d\n",
			s->mem_size ? s->mem_size : data_size, r);
		Object_RELEASE_IF(memObj);
		return -1;
	}
	r = MinkCom_getMemoryObjectInfo(memObj, &mem_addr, &mem_size);
	if (r || !mem_addr || mem_size < data_size) {
		fprintf(stderr, "gf_probe: irq memobj info failed r=%d\n", r);
		Object_RELEASE_IF(memObj);
		return -1;
	}

	memset(mem_addr, 0, mem_size);
	if (buf && len)
		memcpy(mem_addr, buf, len);

	memset(req, 0, sizeof(req));
	put_u64(req + 0, 0);
	put_u32(req + 8, s->token++);
	put_u32(req + 12, op);
	put_u64(req + 16, ms_since_midnight());
	put_u32(req + 24, 0);
	put_u32(req + 32, cmd);
	put_u32(req + 36, len);

	memset(rsp, 0, sizeof(rsp));
	memset(req_out, 0xEE, sizeof(req_out));
	memset(rsp_out, 0xEE, sizeof(rsp_out));

	r = compat_send_request(s->app, req, sizeof(req), rsp, sizeof(rsp),
				offsets, sizeof(offsets), s->is64, req_out,
				&req_out_len, rsp_out, &rsp_out_len, memObj);
	if (req_out_len >= 8 && !get_u32(req_out + 0) && !get_u32(req_out + 4))
		fprintf(stderr, "gf_probe: irq req_out[0..8] still zero (offsets not patched)\n");
	*ta_status = rsp_out_len >= 4 ? get_u32(rsp_out + 0) : 0xffffffffu;
	*ta_ret = rsp_out_len >= 8 ? get_u32(rsp_out + 4) : 0xffffffffu;

	if (!r && buf && len)
		memcpy(buf, mem_addr, len);

	Object_RELEASE_IF(memObj);
	return r;
}

static int irq_send_1016(struct gf_irq_state *s, const char *tag,
			 unsigned char *ev, uint32_t *ta_status,
			 uint32_t *ta_ret)
{
	uint32_t step = get_u32(ev + 140);
	int32_t r;

	r = ta_send_mem(s, 1, 1016, ev, GF_IRQ_EVENT_LEN, ta_status, ta_ret);
	printf("gf_probe: irq %s req_step=%u r=%d status=%u ret=%u "
	       "flags=0x%08x type=%u step=%u f136=%u f144=%u f148=%u f156=%u\n",
	       tag, step, r, *ta_status, *ta_ret, get_u32(ev + 96),
	       get_u32(ev + 100), get_u32(ev + 140), get_u32(ev + 136),
	       get_u32(ev + 144), get_u32(ev + 148), get_u32(ev + 156));
	return r;
}

static int irq_handle(struct gf_irq_state *s)
{
	unsigned char ev[GF_IRQ_EVENT_LEN];
	uint32_t status = 0xffffffffu;
	uint32_t tr = 0xffffffffu;
	uint32_t type;
	int r, i = 0;

	memset(ev, 0, sizeof(ev));
	/* Same fields gf_hal_milan_function_customize prepares before step 1. */
	ev[0x2b9] = 0x00;
	ev[0x2ba] = 0x00;
	ev[0x2bb] = 0x00;
	ev[0x2bc] = 0x02;
	put_u32(ev + 156, 512);
	put_u32(ev + 140, 1);

	r = irq_send_1016(s, "prepare", ev, &status, &tr);
	if (r || tr || (status && status != GF_IRQ_PENDING))
		return -1;

	if (get_u32(ev + 140) == 4) {
		r = irq_send_1016(s, "step4", ev, &status, &tr);
		if (r || tr || (status && status != GF_IRQ_PENDING))
			return 0;
	}
	if (get_u32(ev + 140) == 5) {
		r = irq_send_1016(s, "step5", ev, &status, &tr);
		if (r || tr || (status && status != GF_IRQ_PENDING))
			return 0;
	}

	type = get_u32(ev + 100);
	if (type <= 2 || type == 4) {
		for (i = 0; (status == GF_IRQ_PENDING || get_u32(ev + 140) == 2) && i < 64; i++) {
			put_u32(ev + 140, 2);
			r = irq_send_1016(s, "capture", ev, &status, &tr);
			if (r || tr || (status && status != GF_IRQ_PENDING))
				break;
		}
	}

	printf("gf_probe: irq processed events=%d status=%u flags=0x%08x type=%u "
	       "step=%u ret=%u progress=%u fid=%u index=%u rem=%u match=%u\n",
	       i, status, get_u32(ev + 96), get_u32(ev + 100), get_u32(ev + 140),
	       tr, get_u32(ev + 136), get_u32(ev + 116), get_u32(ev + 120),
	       (unsigned)(ev[124] | ((unsigned)ev[125] << 8)),
	       (unsigned)ev[132]);
	if (!s->auto_save && !s->wait_auth)
		hex_dump("irq_event", ev, 0x300, 0x300);

	if ((ev[98] & 0x05) && s->gf_fd >= 0) {
		printf("gf_probe: TA requested chip reset (flags=0x%08x)\n",
		       get_u32(ev + 96));
		ioctl(s->gf_fd, GF_IOC_RESET);
	}

	if ((get_u32(ev + 96) & 0x80) && type == 0 && !status && !tr) {
		uint32_t gid_ev = get_u32(ev + 116);
		uint32_t fid_ev = get_u32(ev + 120);
		unsigned rem = (unsigned)(ev[124] | ((unsigned)ev[125] << 8));

		printf("gf_probe: ENROLL_PROGRESS gid=%u fid=%u rem=%u progress=%u\n",
		       gid_ev, fid_ev, rem, get_u32(ev + 136));
		if (s->auto_save && rem == 0 && fid_ev != 0) {
			unsigned char save_buf[108] = {0};
			unsigned char post_buf[96] = {0};
			uint32_t st2 = 0xffffffffu, tr2 = 0xffffffffu;
			int r2;

			put_u32(save_buf + 96, gid_ev);
			put_u32(save_buf + 100, fid_ev);
			r2 = ta_send_mem(s, 1, 1012, save_buf, sizeof(save_buf),
					 &st2, &tr2);
			printf("gf_probe: SAVE(1012) gid=%u fid=%u r=%d status=%u ret=%u\n",
			       gid_ev, fid_ev, r2, st2, tr2);
			if (!r2 && !st2 && !tr2) {
				ta_send_mem(s, 1, 1008, post_buf,
					    sizeof(post_buf), &st2, &tr2);
				printf("gf_probe: POST_ENROLL(1008) status=%u ret=%u\n",
				       st2, tr2);
				s->done = 1;
			}
		}
	} else if (s->auto_save && (get_u32(ev + 96) & 0x80) && type == 0 &&
		   status == GF_ERROR_DUPLICATE_FP && !tr) {
		printf("gf_probe: ENROLL_DUPLICATE_FINGER status=%u\n", status);
		s->done = -3;
	} else if (s->wait_auth && get_u32(ev + 96) != 0 && type == 1 && !tr) {
		uint32_t gid_ev = get_u32(ev + 116);
		uint32_t fid_ev = get_u32(ev + 120);

		if (status == 0 && fid_ev != 0) {
			printf("gf_probe: AUTH_MATCH gid=%u fid=%u\n",
			       gid_ev, fid_ev);
			s->done = 1;
		} else if (status == GF_ERROR_NOT_MATCH ||
			   status == GF_ERROR_ALGO_FAKE) {
			printf("gf_probe: AUTH_NO_MATCH status=%u\n", status);
			s->done = -1;
		}
	}

	return 0;
}

static int gf_irq_session(struct gf_irq_state *s, int fd, int seconds)
{
	struct timeval start, now;
	int nlfd;
	unsigned char buf[128];
	int events = 0;

	nlfd = gf_nl_register();
	if (nlfd < 0)
		return -1;

	printf("gf_probe: ENABLE_IRQ rc=%d\n", ioctl(fd, GF_IOC_ENABLE_IRQ));
	printf("gf_probe: waiting %d s for netlink IRQ events\n", seconds);
	fflush(stdout);

	gettimeofday(&start, NULL);
	for (;;) {
		struct pollfd p = { .fd = nlfd, .events = POLLIN };
		struct nlmsghdr *nlh = (struct nlmsghdr *)buf;
		unsigned char event;
		long elapsed_ms, left_ms;
		ssize_t n;
		int pr;

		if (g_stop) {
			s->done = -2;
			break;
		}

		gettimeofday(&now, NULL);
		elapsed_ms = (now.tv_sec - start.tv_sec) * 1000L +
			     (now.tv_usec - start.tv_usec) / 1000L;
		left_ms = (long)seconds * 1000L - elapsed_ms;
		if (left_ms <= 0)
			break;

		pr = poll(&p, 1, (int)left_ms);
		if (pr < 0) {
			if (g_stop) {
				s->done = -2;
				break;
			}
			if (errno == EINTR)
				continue;
			fprintf(stderr, "gf_probe: poll: %s\n",
				strerror(errno));
			break;
		}
		if (!pr)
			break;

		n = recv(nlfd, buf, sizeof(buf), 0);
		if (n < (ssize_t)(NLMSG_HDRLEN + 1))
			continue;
		event = ((unsigned char *)nlh)[NLMSG_HDRLEN];
		printf("gf_probe: netlink event=%u len=%zd\n", event, n);
		fflush(stdout);
		if (event != 1)
			continue;
		events++;
		if (irq_handle(s))
			printf("gf_probe: irq handling failed\n");
		fflush(stdout);
		if (s->done)
			break;
	}

	printf("gf_probe: IRQ wait finished events=%d\n", events);
	ioctl(fd, GF_IOC_DISABLE_IRQ);
	close(nlfd);
	return 0;
}

#define GK_APP_REGISTRY_UID	151
#define GK_KEYMASTER_UID	150
#define GK_OP_ENROLL		0x21001
#define GK_OP_VERIFY		0x21002
#define GK_STATE_MAGIC		"LPGK\x01\x00\x00\x00"

static Object gk_root = Object_NULL;
static Object gk_env = Object_NULL;
static Object gk_reg = Object_NULL;
static Object gk_km = Object_NULL;
static Object gk_app = Object_NULL;
static uint32_t gk_uid;
static unsigned char gk_handle[128];
static size_t gk_handle_len;
static unsigned char gk_secret[64];
static size_t gk_secret_len;
static uint32_t gk_gid = 1000;

static int child_open_bytes(Object parent, const void *data, size_t len,
			    Object *out)
{
	ObjectArg a[2] = {0};
	int32_t r;

	a[0].bi.ptr = data;
	a[0].bi.size = len;
	a[1].o = Object_NULL;
	r = Object_invoke(parent, 0, a, ObjectCounts_pack(1, 0, 0, 1));
	if (r || Object_isNull(a[1].o))
		return -1;
	*out = a[1].o;
	return 0;
}

static int gk_provision_state(const char *state_path)
{
	unsigned char cbor[256], req[264], rsp[4096];
	QCBOREncodeContext enc;
	QCBORDecodeContext dec;
	QCBORItem item;
	UsefulBufC encoded;
	UsefulBufC found = NULLUsefulBufC;
	size_t cap = sizeof(rsp);
	uint32_t status, plen;
	uint64_t hlen64;
	uint32_t slen32 = 32;
	ObjectArg a[2] = {0};
	int fd, rc = -1;

	if (getrandom(&gk_uid, sizeof(gk_uid), 0) != sizeof(gk_uid) ||
	    getrandom(gk_secret, 32, 0) != 32)
		goto out;
	gk_uid |= 0x80000000u;
	gk_secret_len = 32;

	QCBOREncode_Init(&enc, (UsefulBuf){cbor, sizeof(cbor)});
	QCBOREncode_OpenMap(&enc);
	QCBOREncode_AddUInt64ToMapN(&enc, 3, gk_uid);
	QCBOREncode_AddBytesToMapN(&enc, 8,
				   (UsefulBufC){gk_secret, gk_secret_len});
	QCBOREncode_CloseMap(&enc);
	if (QCBOREncode_Finish(&enc, &encoded) != QCBOR_SUCCESS)
		goto out;

	put_u32(req, GK_OP_ENROLL);
	memcpy(req + 4, encoded.ptr, encoded.len);
	memset(rsp, 0, sizeof(rsp));
	a[0].bi.ptr = req;
	a[0].bi.size = encoded.len + 4;
	a[1].b.ptr = rsp;
	a[1].b.size = cap;
	if (Object_invoke(gk_app, 0, a, ObjectCounts_pack(1, 1, 0, 0)) ||
	    a[1].b.size > cap)
		goto out;
	cap = a[1].b.size;
	if (cap < 8) {
		fprintf(stderr, "gf_probe: Gatekeeper enroll short response (%zu)\n",
			cap);
		goto out;
	}
	status = get_u32(rsp);
	plen = get_u32(rsp + 4);
	if (status || !plen || plen > cap - 8) {
		fprintf(stderr, "gf_probe: Gatekeeper enroll status=%d payload=%u\n",
			(int32_t)status, plen);
		goto out;
	}

	QCBORDecode_Init(&dec, (UsefulBufC){rsp + 8, plen},
			 QCBOR_DECODE_MODE_NORMAL);
	if (QCBORDecode_GetNext(&dec, &item) || item.uDataType != QCBOR_TYPE_MAP)
		goto out;
	while (item.uNextNestLevel) {
		if (QCBORDecode_GetNext(&dec, &item))
			goto out;
		if (item.uNestingLevel == 1 &&
		    item.uLabelType == QCBOR_TYPE_INT64 &&
		    item.label.int64 == 6 &&
		    item.uDataType == QCBOR_TYPE_BYTE_STRING &&
		    item.val.string.len > 0 &&
		    item.val.string.len <= sizeof(gk_handle))
			found = item.val.string;
	}
	if (!found.ptr || QCBORDecode_Finish(&dec))
		goto out;

	memcpy(gk_handle, found.ptr, found.len);
	gk_handle_len = found.len;
	hlen64 = (uint64_t)gk_handle_len;

	fd = open(state_path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
	if (fd < 0) {
		fprintf(stderr, "gf_probe: open(%s) for write failed: %s\n",
			state_path, strerror(errno));
		goto out;
	}
	if (write(fd, GK_STATE_MAGIC, 8) == 8 &&
	    write(fd, &gk_uid, 4) == 4 &&
	    write(fd, &slen32, 4) == 4 &&
	    write(fd, gk_secret, 32) == 32 &&
	    write(fd, &hlen64, 8) == 8 &&
	    write(fd, gk_handle, gk_handle_len) == (ssize_t)gk_handle_len &&
	    fsync(fd) == 0)
		rc = 0;
	close(fd);
	if (!rc)
		printf("gf_probe: provisioned Gatekeeper state %s (gkid=0x%08x, %zu bytes)\n",
		       state_path, gk_uid, gk_handle_len);
out:
	explicit_bzero(cbor, sizeof(cbor));
	explicit_bzero(req, sizeof(req));
	explicit_bzero(rsp, sizeof(rsp));
	return rc;
}

static void gk_close(void)
{
	Object_RELEASE_IF(gk_app);
	Object_RELEASE_IF(gk_km);
	Object_RELEASE_IF(gk_reg);
	Object_RELEASE_IF(gk_env);
	Object_RELEASE_IF(gk_root);
	explicit_bzero(gk_handle, sizeof(gk_handle));
	explicit_bzero(gk_secret, sizeof(gk_secret));
	gk_handle_len = 0;
	gk_secret_len = 0;
}

static int gk_open(const char *state_path, const char *pin, int gk_auto)
{
	unsigned char *st = NULL;
	size_t stlen = 0;
	uint64_t hlen;
	uint32_t registry = GK_APP_REGISTRY_UID;
	uint32_t service = GK_KEYMASTER_UID;
	struct stat sb;

	if (!state_path)
		return -1;

	if (MinkCom_getRootEnvObject(&gk_root) ||
	    MinkCom_getClientEnvObject(gk_root, &gk_env) ||
	    child_open_bytes(gk_env, &registry, 4, &gk_reg) ||
	    child_open_bytes(gk_reg, "keymaster64", 11, &gk_km) ||
	    child_open_bytes(gk_km, &service, 4, &gk_app)) {
		fprintf(stderr, "gf_probe: Gatekeeper service unavailable\n");
		return -1;
	}

	if (stat(state_path, &sb) != 0) {
		if (!gk_auto || errno != ENOENT || gk_provision_state(state_path)) {
			gk_close();
			return -1;
		}
		return 0;
	}

	st = read_file(state_path, &stlen);
	if (!st) {
		gk_close();
		return -1;
	}
	if (stlen >= 24 && !memcmp(st, GK_STATE_MAGIC, 8)) {
		uint32_t slen = 0;

		memcpy(&gk_uid, st + 8, 4);
		memcpy(&slen, st + 12, 4);
		if (!slen || slen > sizeof(gk_secret) || stlen < 16 + slen + 8) {
			fprintf(stderr, "gf_probe: invalid v1 Gatekeeper secret\n");
			explicit_bzero(st, stlen);
			free(st);
			gk_close();
			return -1;
		}
		memcpy(gk_secret, st + 16, slen);
		gk_secret_len = slen;
		memcpy(&hlen, st + 16 + slen, 8);
		if (!hlen || hlen > sizeof(gk_handle) ||
		    hlen != stlen - 24 - slen) {
			fprintf(stderr, "gf_probe: invalid v1 Gatekeeper handle\n");
			explicit_bzero(st, stlen);
			free(st);
			gk_close();
			return -1;
		}
		memcpy(gk_handle, st + 24 + slen, (size_t)hlen);
		gk_handle_len = (size_t)hlen;
	} else {
		const char *use_pin = pin ? pin : "123456";
		size_t plen = strlen(use_pin);

		if (stlen < 12 || !plen || plen > sizeof(gk_secret)) {
			fprintf(stderr, "gf_probe: short Gatekeeper state file\n");
			explicit_bzero(st, stlen);
			free(st);
			gk_close();
			return -1;
		}
		memcpy(&gk_uid, st, 4);
		memcpy(&hlen, st + 4, 8);
		if (!hlen || hlen > sizeof(gk_handle) || hlen > stlen - 12) {
			fprintf(stderr, "gf_probe: invalid Gatekeeper handle length\n");
			explicit_bzero(st, stlen);
			free(st);
			gk_close();
			return -1;
		}
		memcpy(gk_handle, st + 12, (size_t)hlen);
		gk_handle_len = (size_t)hlen;
		memcpy(gk_secret, use_pin, plen);
		gk_secret_len = plen;
	}
	explicit_bzero(st, stlen);
	free(st);

	printf("gf_probe: Gatekeeper handle ready (gkid=0x%08x, %zu bytes)\n",
	       gk_uid, gk_handle_len);
	return 0;
}

static int gk_num(const QCBORItem *item, uint64_t *v)
{
	if (item->uDataType == QCBOR_TYPE_INT64) {
		if (item->val.int64 < 0)
			return -1;
		*v = (uint64_t)item->val.int64;
		return 0;
	}
	if (item->uDataType == QCBOR_TYPE_UINT64) {
		*v = item->val.uint64;
		return 0;
	}
	return -1;
}

/* Mint a 69-byte packed hw_auth_token_t from the live 1006 challenge. */
static int gk_hat(const unsigned char challenge[8], unsigned char hat[69])
{
	unsigned char cbor[400], req[420], rsp[4096];
	QCBOREncodeContext enc;
	QCBORDecodeContext dec;
	QCBORItem item;
	UsefulBufC encoded;
	UsefulBufC mac = NULLUsefulBufC;
	uint64_t cv = 0, user_id = 0, auth_id = 0, timestamp = 0;
	uint64_t challenge_v = get_u64(challenge);
	uint32_t auth_type = 0, version = 0;
	int have_cv = 0, have_uid = 0, have_aid = 0, have_type = 0;
	int have_ts = 0, have_ver = 0, rc = -1;
	size_t cap = sizeof(rsp);
	uint32_t status, plen;
	ObjectArg a[2] = {0};

	QCBOREncode_Init(&enc, (UsefulBuf){cbor, sizeof(cbor)});
	QCBOREncode_OpenMap(&enc);
	QCBOREncode_AddUInt64ToMapN(&enc, 3, gk_uid);
	QCBOREncode_AddUInt64ToMapN(&enc, 4, challenge_v);
	QCBOREncode_AddBytesToMapN(&enc, 6,
				   (UsefulBufC){gk_handle, gk_handle_len});
	QCBOREncode_AddBytesToMapN(&enc, 9,
				   (UsefulBufC){gk_secret, gk_secret_len});
	QCBOREncode_CloseMap(&enc);
	if (QCBOREncode_Finish(&enc, &encoded) != QCBOR_SUCCESS) {
		fprintf(stderr, "gf_probe: Gatekeeper encode failed\n");
		goto out;
	}

	put_u32(req, GK_OP_VERIFY);
	memcpy(req + 4, encoded.ptr, encoded.len);
	memset(rsp, 0, sizeof(rsp));
	a[0].bi.ptr = req;
	a[0].bi.size = encoded.len + 4;
	a[1].b.ptr = rsp;
	a[1].b.size = cap;
	if (Object_invoke(gk_app, 0, a, ObjectCounts_pack(1, 1, 0, 0)) ||
	    a[1].b.size > cap) {
		fprintf(stderr, "gf_probe: Gatekeeper transport failed\n");
		goto out;
	}
	cap = a[1].b.size;
	if (cap < 8) {
		fprintf(stderr, "gf_probe: Gatekeeper verify short response (%zu)\n",
			cap);
		goto out;
	}
	status = get_u32(rsp);
	plen = get_u32(rsp + 4);
	if (status || !plen || plen > cap - 8) {
		fprintf(stderr, "gf_probe: Gatekeeper verify status=%d payload=%u\n",
			(int32_t)status, plen);
		goto out;
	}

	QCBORDecode_Init(&dec, (UsefulBufC){rsp + 8, plen},
			 QCBOR_DECODE_MODE_NORMAL);
	if (QCBORDecode_GetNext(&dec, &item) || item.uDataType != QCBOR_TYPE_MAP)
		goto out;
	while (item.uNextNestLevel) {
		uint64_t v;

		if (QCBORDecode_GetNext(&dec, &item))
			goto out;
		if (item.uNestingLevel != 1 || item.uLabelType != QCBOR_TYPE_INT64)
			continue;
		switch (item.label.int64) {
		case 4:
			if (gk_num(&item, &cv))
				goto out;
			have_cv = 1;
			break;
		case 11:
			if (gk_num(&item, &v) || v > 0xff)
				goto out;
			version = (uint32_t)v;
			have_ver = 1;
			break;
		case 12:
			if (gk_num(&item, &user_id))
				goto out;
			have_uid = 1;
			break;
		case 13:
			if (gk_num(&item, &auth_id))
				goto out;
			have_aid = 1;
			break;
		case 14:
			if (gk_num(&item, &v) || v > 0xffffffffu)
				goto out;
			auth_type = (uint32_t)v;
			have_type = 1;
			break;
		case 15:
			if (gk_num(&item, &timestamp))
				goto out;
			have_ts = 1;
			break;
		case 16:
			if (item.uDataType != QCBOR_TYPE_BYTE_STRING ||
			    item.val.string.len < 32)
				goto out;
			mac = item.val.string;
			break;
		default:
			break;
		}
	}
	if (QCBORDecode_Finish(&dec) || !have_cv || !have_ver || !have_uid ||
	    !have_aid || !have_type || !have_ts || !mac.ptr ||
	    cv != challenge_v) {
		fprintf(stderr, "gf_probe: Gatekeeper token incomplete or challenge mismatch\n");
		goto out;
	}

	memset(hat, 0, 69);
	hat[0] = (unsigned char)version;
	put_u64(hat + 1, cv);
	put_u64(hat + 9, user_id);
	put_u64(hat + 17, auth_id);
	put_u32(hat + 25, auth_type);
	put_u64(hat + 29, timestamp);
	memcpy(hat + 37, mac.ptr, 32);

	printf("gf_probe: Gatekeeper HAT version=%u challenge=%016llx uid=%016llx auth=%016llx type=%u ts=%016llx\n",
	       version, (unsigned long long)cv, (unsigned long long)user_id,
	       (unsigned long long)auth_id, auth_type,
	       (unsigned long long)timestamp);
	rc = 0;
out:
	explicit_bzero(cbor, sizeof(cbor));
	explicit_bzero(req, sizeof(req));
	explicit_bzero(rsp, sizeof(rsp));
	return rc;
}

static int parse_cmd(const char *spec, struct gf_cmd *c)
{
	char *dup, *p, *save = NULL;
	unsigned long v;
	int field = 0;

	memset(c, 0, sizeof(*c));
	dup = strdup(spec);
	if (!dup)
		return -1;

	p = strtok_r(dup, ":", &save);
	while (p && field < 3) {
		char *end = NULL;

		errno = 0;
		v = strtoul(p, &end, 0);
		if (errno || end == p || *end) {
			free(dup);
			return -1;
		}
		if (field == 0)
			c->op = (uint32_t)v;
		else if (field == 1)
			c->cmd = (uint32_t)v;
		else
			c->len = (uint32_t)v;
		field++;
		p = strtok_r(NULL, ":", &save);
	}

	if (field != 3) {
		free(dup);
		return -1;
	}

	if (p && !strcmp(p, "KM")) {
		c->use_km = 1;
	} else if (p && !strcmp(p, "HAT")) {
		if (c->op != 1 || c->cmd != 1007 || c->len != 176) {
			free(dup);
			return -1;
		}
		c->use_hat = 1;
	} else if (p && !strcmp(p, "SAVE")) {
		if (c->op != 1 || c->cmd != 1012 || c->len != 108) {
			free(dup);
			return -1;
		}
		c->use_save = 1;
	} else if (p && !strcmp(p, "AUTH")) {
		if (c->op != 1 || c->cmd != 1010 || c->len != 120) {
			free(dup);
			return -1;
		}
		c->use_auth = 1;
	} else if (p && !strcmp(p, "GROUP")) {
		if (c->op != 1 || c->cmd != 1014 || c->len != 100) {
			free(dup);
			return -1;
		}
		c->use_group = 1;
	} else if (p && !strcmp(p, "REMOVE")) {
		if (c->op != 1 || c->cmd != 1013 || c->len != 192) {
			free(dup);
			return -1;
		}
		c->use_remove = 1;
	} else if (p && p[0] == '@') {
		if (!p[1] || strchr(p + 1, ':')) {
			free(dup);
			return -1;
		}
		if (c->op == 1 && c->cmd == 1113 && c->len == 0x7d008)
			c->model_packet = strchr(spec, '@') + 1;
		else
			c->data_file = strchr(spec, '@') + 1;
	} else if (p) {
		if (hex_to_bytes(p, c->payload, sizeof(c->payload),
				 &c->payload_len)) {
			free(dup);
			return -1;
		}
	}

	free(dup);

	return 0;
}

#define KM_APP_NAME				"keymaster64"
#define KM_GET_AUTH_TOKEN_KEY			0x205
#define KM_AUTH_TYPE_FINGERPRINT		2
#define KM_RSP_LEN				256

/* The lapis Linux stack has one Keymaster sharing participant. Accept only
 * its stock fixed-width CBOR responses, and never log the response bodies. */
static int km_boot_negotiate(Object km)
{
	unsigned char req[73] = {0}, echo[73], rsp[KM_RSP_LEN] = {0};
	size_t en = 0, rn = 0;
	int rc = -1;

	put_u32(req, 0x220e);
	if (compat_send_request(km, req, 4, rsp, sizeof(rsp), NULL, 0, 1,
				echo, &en, rsp, &rn, Object_NULL) || rn < 81 ||
	    get_u32(rsp) || get_u32(rsp + 4) != 73 ||
	    memcmp(rsp + 8, "\xa2\x18\x29\x58\x20", 5) ||
	    memcmp(rsp + 45, "\x18\x2a\x58\x20", 4))
		goto out;
	put_u32(req, 0x220f);
	memcpy(req + 4, "\xa1\x18\x2b\x58\x40", 5);
	memcpy(req + 9, rsp + 13, 32);
	memcpy(req + 41, rsp + 49, 32);
	memset(rsp, 0, sizeof(rsp));
	if (!compat_send_request(km, req, sizeof(req), rsp, sizeof(rsp), NULL, 0,
				 1, echo, &en, rsp, &rn, Object_NULL) && rn >= 45 &&
	    !get_u32(rsp) && get_u32(rsp + 4) == 37 &&
	    !memcmp(rsp + 8, "\xa1\x18\x2c\x58\x20", 5))
		rc = 0;
out:
	explicit_bzero(req, sizeof(req));
	explicit_bzero(echo, sizeof(echo));
	explicit_bzero(rsp, sizeof(rsp));
	return rc;
}

static int km_get_key(Object loader, const char *km_image,
		      unsigned char *key, size_t key_len)
{
	unsigned char km_req[8], km_req_out[8];
	size_t req_out_len = 0, rsp_out_len = 0;
	Object km = Object_NULL;
	int32_t r;

	static const char *const km_names[] = {
		"keymaster64", "keymaster", "keymaste", "keymint", "KeyMint",
		"keymint64", "km", NULL,
	};
	const char *const *n;

	r = -1;
	for (n = km_names; *n; n++) {
		r = compat_lookup_ta(loader, *n, &km);
		printf("gf_probe: km lookupTA(%s) ret=%d obj=%s\n", *n, r,
		       Object_isNull(km) ? "null" : "ok");
		if (!r && !Object_isNull(km))
			break;
		Object_RELEASE_IF(km);
		km = Object_NULL;
	}

	if ((r || Object_isNull(km)) && km_image) {
		unsigned char *image;
		size_t image_len = 0, dist_len = 0;
		char dist[256];

		Object_RELEASE_IF(km);
		km = Object_NULL;
		image = read_file(km_image, &image_len);
		if (!image)
			return -1;
		memset(dist, 0, sizeof(dist));
		r = compat_load_from_buffer(loader, image, image_len,
					    KM_APP_NAME, dist, sizeof(dist),
					    &dist_len, &km);
		free(image);
		printf("gf_probe: km loadFromBuffer ret=%d obj=%s dist='%.*s'\n",
		       r, Object_isNull(km) ? "null" : "ok", (int)dist_len,
		       dist);
	}

	if (r || Object_isNull(km)) {
		printf("gf_probe: KM OPEN FAILED\n");
		Object_RELEASE_IF(km);
		return -1;
	}

	memset(km_req, 0, sizeof(km_req));
	put_u32(km_req + 0, KM_GET_AUTH_TOKEN_KEY);
	put_u32(km_req + 4, KM_AUTH_TYPE_FINGERPRINT);
	memset(key, 0, key_len);

	r = compat_send_request(km, km_req, sizeof(km_req), key, key_len,
				NULL, 0, 1, km_req_out, &req_out_len, key,
				&rsp_out_len, Object_NULL);
	if (!r && rsp_out_len >= 4 && (int32_t)get_u32(key) == -10020 &&
	    !km_boot_negotiate(km)) {
		memset(key, 0, key_len);
		r = compat_send_request(km, km_req, sizeof(km_req), key, key_len,
					NULL, 0, 1, km_req_out, &req_out_len, key,
					&rsp_out_len, Object_NULL);
	}
	printf("gf_probe: km sendRequest ret=%d (0x%x) rspOut_len=%zu\n", r,
	       (unsigned)r, rsp_out_len);
	printf("gf_probe: km status=0x%x offset=%u len=%u\n", get_u32(key),
	       get_u32(key + 4), get_u32(key + 8));

	Object_RELEASE_IF(km);

	return (r || rsp_out_len < 12 || get_u32(key) ||
		get_u32(key + 4) != 12 || !get_u32(key + 8) ||
		get_u32(key + 8) > rsp_out_len - 12) ? -1 : 0;
}

static void usage(const char *argv0)
{
	fprintf(stderr,
		"usage: %s <app_name> <image_path> [--cmd OP:CMD:LEN[:HEXPAYLOAD|KM|HAT|SAVE|AUTH|@MODEL_PACKET]]...\n"
		"          [--no-embed] [--is64 0|1] [--no-unload]\n"
		"          [--km-key] [--km-image PATH] [--mem-size N]\n"
		"          [--gk-state PATH --gk-pin PIN] [--gid N]\n"
		"          [--fid N --index N]  (for SAVE cmd 1012 / REMOVE cmd 1013)\n"
		"          [--opid N]           (for AUTH cmd 1010)\n"
		"          [--gf-dev] [--irq SECONDS] [--auto-save] [--wait-auth]\n", argv0);
}

int main(int argc, char *argv[])
{
	const char *app_name;
	const char *image_path;
	struct gf_cmd cmds[GF_MAX_CMDS];
	int ncmds = 0;
	int embed = 1;
	int is64_override = -1;
	int do_unload = 1;
	int hold_secs = 0;
	int gf_dev = 0;
	int irq_secs = 0;
	int auto_save = 0;
	int wait_auth = 0;
	int gf_fd = -1;
	struct gf_irq_state irq_state;
	int km_key = 0;
	int model_run = 0, model_match = 0;
	int handoff = 0;
	int need_hat = 0;
	int need_save = 0;
	int need_auth = 0;
	int gk_auto = 0;
	uint32_t save_fid = 0;
	uint32_t save_index = 0;
	uint64_t auth_opid = 0;
	const char *km_image = NULL;
	const char *gk_state = NULL;
	const char *gk_pin_arg = NULL;
	size_t mem_req = 0;
	unsigned char km_rsp[KM_RSP_LEN];
	unsigned char challenge[8] = {0};
	int got_challenge = 0;
	unsigned char *image = NULL;
	size_t image_len = 0;
	unsigned char req[GF_REQ_LEN];
	unsigned char rsp[GF_RSP_LEN];
	unsigned char req_out[GF_REQ_LEN];
	unsigned char rsp_out[GF_RSP_LEN];
	uint32_t offsets[1];
	char dist[256];
	size_t dist_len = 0;
	size_t req_out_len = 0, rsp_out_len = 0;
	uint32_t is64 = 0;
	uint32_t token = 1;
	Object rootEnv = Object_NULL;
	Object clientEnv = Object_NULL;
	Object loader = Object_NULL;
	Object app = Object_NULL;
	int32_t r;
	int ret = 0;
	int i, k;

	setvbuf(stdout, NULL, _IONBF, 0);
	setvbuf(stderr, NULL, _IONBF, 0);

	if (argc < 3) {
		usage(argv[0]);
		return 2;
	}

	app_name = argv[1];
	image_path = argv[2];

	for (i = 3; i < argc; i++) {
		if (!strcmp(argv[i], "--cmd") && i + 1 < argc) {
			if (ncmds >= GF_MAX_CMDS) {
				fprintf(stderr, "gf_probe: too many --cmd\n");
				return 2;
			}
			if (parse_cmd(argv[++i], &cmds[ncmds])) {
				fprintf(stderr, "gf_probe: bad --cmd '%s'\n",
					argv[i]);
				return 2;
			}
			model_run |= cmds[ncmds].model_packet != NULL;
			need_hat |= cmds[ncmds].use_hat;
			need_save |= cmds[ncmds].use_save;
			need_auth |= cmds[ncmds].use_auth;
			ncmds++;
		} else if (!strcmp(argv[i], "--no-embed")) {
			embed = 0;
		} else if (!strcmp(argv[i], "--challenge-fd3")) {
			handoff = 1;
		} else if (!strcmp(argv[i], "--is64") && i + 1 < argc) {
			is64_override = (int)strtoul(argv[++i], NULL, 0);
		} else if (!strcmp(argv[i], "--no-unload")) {
			do_unload = 0;
		} else if (!strcmp(argv[i], "--hold") && i + 1 < argc) {
			hold_secs = (int)strtoul(argv[++i], NULL, 0);
		} else if (!strcmp(argv[i], "--gf-dev")) {
			gf_dev = 1;
		} else if (!strcmp(argv[i], "--irq") && i + 1 < argc) {
			irq_secs = (int)strtoul(argv[++i], NULL, 0);
			gf_dev = 1;
		} else if (!strcmp(argv[i], "--auto-save")) {
			auto_save = 1;
		} else if (!strcmp(argv[i], "--wait-auth")) {
			wait_auth = 1;
		} else if (!strcmp(argv[i], "--km-key")) {
			km_key = 1;
		} else if (!strcmp(argv[i], "--km-image") && i + 1 < argc) {
			km_image = argv[++i];
		} else if (!strcmp(argv[i], "--mem-size") && i + 1 < argc) {
			mem_req = strtoul(argv[++i], NULL, 0);
		} else if (!strcmp(argv[i], "--gk-state") && i + 1 < argc) {
			gk_state = argv[++i];
		} else if (!strcmp(argv[i], "--gk-pin") && i + 1 < argc) {
			gk_pin_arg = argv[++i];
		} else if (!strcmp(argv[i], "--gk-auto")) {
			gk_auto = 1;
		} else if (!strcmp(argv[i], "--gid") && i + 1 < argc) {
			gk_gid = (uint32_t)strtoul(argv[++i], NULL, 0);
		} else if (!strcmp(argv[i], "--fid") && i + 1 < argc) {
			save_fid = (uint32_t)strtoul(argv[++i], NULL, 0);
		} else if (!strcmp(argv[i], "--index") && i + 1 < argc) {
			save_index = (uint32_t)strtoul(argv[++i], NULL, 0);
		} else if (!strcmp(argv[i], "--opid") && i + 1 < argc) {
			auth_opid = strtoull(argv[++i], NULL, 0);
		} else {
			usage(argv[0]);
			return 2;
		}
	}

	if (model_run && !embed)
		return 2;
	if (need_hat && (!gk_state || (!gk_pin_arg && !gk_auto))) {
		fprintf(stderr, "gf_probe: HAT requires --gk-state and (--gk-pin or --gk-auto)\n");
		return 2;
	}
	if (handoff && (!challenge_channel_valid() || !embed || !do_unload ||
			hold_secs || !ncmds || cmds[ncmds-1].op != 1 ||
			cmds[ncmds-1].cmd != 1006 || cmds[ncmds-1].len != 104))
		return 2;
	printf("gf_probe: app='%s' image=%s cmds=%d embed=%d is64_override=%d unload=%d\n",
	       app_name, image_path, ncmds, embed, is64_override, do_unload);
	for (i = 0; i < ncmds; i++)
		printf("gf_probe: cmd[%d] op=%u cmd=0x%x len=%u payload=%zu\n",
		       i, cmds[i].op, cmds[i].cmd, cmds[i].len,
		       cmds[i].payload_len);
	if (need_save)
		printf("gf_probe: SAVE(1012) fid=%u index=%u\n",
		       save_fid, save_index);
	if (need_auth)
		printf("gf_probe: AUTH(1010) gid=%u opid=%016llx\n",
		       gk_gid, (unsigned long long)auth_opid);

	is64 = is64_override >= 0 ? (uint32_t)is64_override :
				    (uint32_t)image_is64(image_path);
	printf("gf_probe: is64=%u\n", is64);

	{
		struct sigaction sa;
		memset(&sa, 0, sizeof(sa));
		sa.sa_handler = on_stop_signal;
		sigemptyset(&sa.sa_mask);
		sigaction(SIGINT, &sa, NULL);
		sigaction(SIGTERM, &sa, NULL);
	}

	if (need_hat && gk_open(gk_state, gk_pin_arg, gk_auto)) {
		fprintf(stderr, "gf_probe: Gatekeeper setup failed\n");
		return 4;
	}

	if (gf_dev) {
		gf_fd = gf_dev_open();
		if (gf_fd < 0) {
			if (need_hat)
				gk_close();
			return 1;
		}
	}

	r = MinkCom_getRootEnvObject(&rootEnv);
	printf("gf_probe: MinkCom_getRootEnvObject ret=%d\n", r);
	if (r)
		return 1;

	r = MinkCom_getClientEnvObject(rootEnv, &clientEnv);
	printf("gf_probe: MinkCom_getClientEnvObject ret=%d\n", r);
	if (r) {
		Object_RELEASE_IF(rootEnv);
		return 1;
	}

	r = client_env_open(clientEnv, CQSEEComCompatAppLoader_UID, &loader);
	printf("gf_probe: IClientEnv_open(UID=%u) ret=%d obj=%s\n",
	       CQSEEComCompatAppLoader_UID, r,
	       Object_isNull(loader) ? "null" : "ok");
	if (r) {
		Object_RELEASE_IF(clientEnv);
		Object_RELEASE_IF(rootEnv);
		return 1;
	}

	r = compat_lookup_ta(loader, app_name, &app);
	printf("gf_probe: lookupTA ret=%d obj=%s\n", r,
	       Object_isNull(app) ? "null" : "ok");

	if (r || Object_isNull(app)) {
		Object_RELEASE_IF(app);
		app = Object_NULL;

		image = read_file(image_path, &image_len);
		if (!image) {
			Object_RELEASE_IF(loader);
			Object_RELEASE_IF(clientEnv);
			Object_RELEASE_IF(rootEnv);
			return 1;
		}
		printf("gf_probe: image %s size %zu\n", image_path, image_len);

		memset(dist, 0, sizeof(dist));
		r = compat_load_from_buffer(loader, image, image_len, app_name,
					   dist, sizeof(dist), &dist_len, &app);
		printf("gf_probe: loadFromBuffer ret=%d obj=%s dist_len=%zu dist='%.*s'\n",
		       r, Object_isNull(app) ? "null" : "ok", dist_len,
		       (int)dist_len, dist);
		free(image);
		image = NULL;

		if (r || Object_isNull(app)) {
			printf("gf_probe: LOAD FAILED result=%d\n", r);
			Object_RELEASE_IF(app);
			Object_RELEASE_IF(loader);
			Object_RELEASE_IF(clientEnv);
			Object_RELEASE_IF(rootEnv);
			return 1;
		}
	}

	printf("gf_probe: LOADED\n");

	if (km_key) {
		memset(km_rsp, 0, sizeof(km_rsp));
		r = km_get_key(loader, km_image, km_rsp, sizeof(km_rsp));
		printf("gf_probe: km_get_key %s\n", r ? "FAILED" : "OK");
		if (r) {
			ret = 4;
			goto unload;
		}
		for (k = 0; k < ncmds; k++) {
			if (!cmds[k].use_km)
				continue;
			memcpy(cmds[k].payload, km_rsp, sizeof(km_rsp));
			cmds[k].payload_len = sizeof(km_rsp);
		}
	}

	for (k = 0; k < ncmds; k++) {
		struct gf_cmd *c = &cmds[k];
		size_t data_size = ((((size_t)c->len + 15) & ~(size_t)15) +
				    0x60) & ~(size_t)0x3f;
		Object memObj = Object_NULL;
		void *mem_addr = NULL;
		size_t mem_size = 0;
		size_t copy_len;

		if (c->use_hat) {
			unsigned char hat[69];

			if (!got_challenge) {
				fprintf(stderr, "gf_probe: HAT command has no live 1006 challenge\n");
				ret = 4;
				break;
			}
			if (gk_hat(challenge, hat)) {
				fprintf(stderr, "gf_probe: no trusted HAT; refusing to fabricate one\n");
				ret = 4;
				break;
			}
			memset(c->payload, 0, c->len);
			put_u32(c->payload + 96, gk_gid);
			c->payload[104] = 0;
			c->payload[105] = 0;
			memcpy(c->payload + 106, hat, sizeof(hat));
			c->payload_len = c->len;
			explicit_bzero(hat, sizeof(hat));
		}
		if (c->use_save) {
			/* gf_hal_save(): len 108, [96]=fid, [100]=index. */
			memset(c->payload, 0, c->len);
			put_u32(c->payload + 96, save_fid);
			put_u32(c->payload + 100, save_index);
			c->payload_len = c->len;
		}
		if (c->use_auth) {
			/* gf_hal_common_authenticate(): len 120, [96]=gid,
			 * [104]=64-bit operation id, [112]=0xffffffff. */
			memset(c->payload, 0, c->len);
			put_u32(c->payload + 96, gk_gid);
			put_u64(c->payload + 104, auth_opid);
			put_u32(c->payload + 112, 0xffffffffu);
			c->payload_len = c->len;
		}
		if (c->use_group) {
			/* gf_hal_common_set_active_group(): len 100, [96]=gid. */
			memset(c->payload, 0, c->len);
			put_u32(c->payload + 96, gk_gid);
			c->payload_len = c->len;
		}
		if (c->use_remove) {
			/* gf_hal_common_remove(): len 192, [96]=gid, [100]=index. */
			memset(c->payload, 0, c->len);
			put_u32(c->payload + 96, gk_gid);
			put_u32(c->payload + 100, save_index);
			c->payload_len = c->len;
		}
		copy_len = c->payload_len < c->len ? c->payload_len : c->len;

		printf("gf_probe: --- cmd[%d] op=%u cmd=0x%x len=%u data_size=%zu token=%u embed=%d\n",
		       k, c->op, c->cmd, c->len, data_size, token, embed);

		if (c->model_packet && !model_match) {
			fprintf(stderr, "no matching series-46 sensor configuration\n");
			ret = 5;
			break;
		}
		if (embed) {
			r = MinkCom_getMemoryObject(rootEnv, mem_req ? mem_req : data_size, &memObj);
			printf("gf_probe: MinkCom_getMemoryObject(%zu) ret=%d (0x%x) obj=%s\n",
			       mem_req ? mem_req : data_size, r, (unsigned)r,
			       Object_isNull(memObj) ? "null" : "ok");
			if (r || Object_isNull(memObj)) {
				printf("gf_probe: MEMORY OBJECT FAILED\n");
				ret = 5;
				Object_RELEASE_IF(memObj);
				break;
			}

			r = MinkCom_getMemoryObjectInfo(memObj, &mem_addr,
							&mem_size);
			printf("gf_probe: MinkCom_getMemoryObjectInfo ret=%d addr=%p size=%zu\n",
			       r, mem_addr, mem_size);
			if (r || !mem_addr || mem_size < data_size) {
				printf("gf_probe: MEMORY OBJECT INFO FAILED\n");
				ret = 5;
				Object_RELEASE_IF(memObj);
				break;
			}

			memset(mem_addr, 0, mem_size);
			if ((c->model_packet || c->data_file) &&
			    stream_file(c->model_packet ? c->model_packet :
					c->data_file, mem_addr, c->len)) {
				fprintf(stderr, "invalid payload file: %s\n",
					c->model_packet ? c->model_packet :
					c->data_file);
				Object_RELEASE_IF(memObj);
				ret = 5;
				break;
			}
			if (copy_len)
				memcpy(mem_addr, c->payload, copy_len);
			printf("gf_probe: memobj zeroed, copied %zu payload bytes\n",
			       copy_len);
		}

		memset(req, 0, sizeof(req));
		put_u64(req + 0, 0);
		put_u32(req + 8, token);
		put_u32(req + 12, c->op);
		put_u64(req + 16, ms_since_midnight());
		put_u32(req + 24, 0);
		put_u32(req + 32, c->cmd);
		put_u32(req + 36, c->len);

		memset(rsp, 0, sizeof(rsp));
		memset(req_out, 0xEE, sizeof(req_out));
		memset(rsp_out, 0xEE, sizeof(rsp_out));

		offsets[0] = 0;

		hex_dump("req_in", req, sizeof(req), sizeof(req));

		r = compat_send_request(app, req, sizeof(req), rsp, sizeof(rsp),
					offsets, embed ? sizeof(offsets) : 0,
					is64, req_out, &req_out_len, rsp_out,
					&rsp_out_len, memObj);
		printf("gf_probe: sendRequest ret=%d (0x%x) reqOut_len=%zu rspOut_len=%zu\n",
		       r, (unsigned)r, req_out_len, rsp_out_len);

		hex_dump("req_out", req_out, req_out_len, sizeof(req_out));
		hex_dump("rsp_out", rsp_out, rsp_out_len, sizeof(rsp_out));
		printf("gf_probe: ta status (rsp[0])=%u (0x%x)\n",
		       get_u32(rsp_out + 0), get_u32(rsp_out + 0));
		printf("gf_probe: ta ret    (rsp[4])=%u (0x%x)\n",
		       get_u32(rsp_out + 4), get_u32(rsp_out + 4));
		printf("gf_probe: req_out[0..8]=%016llx rsp_in[0..8]=%016llx\n",
		       (unsigned long long)((uint64_t)get_u32(req_out + 0) |
				((uint64_t)get_u32(req_out + 4) << 32)),
		       (unsigned long long)((uint64_t)get_u32(rsp + 0) |
				((uint64_t)get_u32(rsp + 4) << 32)));

		if (embed && mem_addr) {
			size_t show = data_size < 512 ? data_size : 512;

			if (!c->use_km && !c->use_hat &&
			    !(c->op == 2 && c->cmd == 0x6d) &&
			    !(c->op == 1 && c->cmd == 1006))
				hex_dump("memobj after", mem_addr, data_size, show);
			if (!r && rsp_out_len >= 8 && !get_u32(rsp_out) &&
			    !get_u32(rsp_out + 4) && c->op == 1 && c->cmd == 1006 &&
			    c->len == 104 && (get_u32((unsigned char *)mem_addr + 96) ||
					       get_u32((unsigned char *)mem_addr + 100))) {
				memcpy(challenge, (unsigned char *)mem_addr + 96, sizeof(challenge));
				got_challenge = 1;
				printf("gf_probe: pre-enroll challenge received challenge=%016llx\n",
				       (unsigned long long)get_u64(challenge));
			}
			if (!r && c->op == 1 && c->cmd == 1000 && c->len >= 552) {
				const unsigned char *p = mem_addr;
				model_match = get_u32(p + 96) == 46 && get_u32(p + 484) == 1 &&
					      p[517] == 1 && !p[545];
				printf("gf_probe: series=%u palm=%u asp=%u variant=%u\n",
				       get_u32((unsigned char *)mem_addr + 96),
				       get_u32((unsigned char *)mem_addr + 484),
				       ((unsigned char *)mem_addr)[517],
				       ((unsigned char *)mem_addr)[545]);
			}
			if (!r && !get_u32(rsp_out) && c->op == 1 &&
			    c->cmd == 1011 && c->len >= 104) {
				printf("gf_probe: auth_id=%016llx\n",
				       (unsigned long long)get_u64((unsigned char *)mem_addr + 96));
			}
			if (!r && !get_u32(rsp_out) && c->op == 1 &&
			    c->cmd == 1015 && c->len >= 180) {
				const unsigned char *p = mem_addr;
				uint32_t cnt = get_u32(p + 96), ei;

				printf("gf_probe: enumerate count=%u\n", cnt);
				for (ei = 0; ei < cnt && ei < 10; ei++)
					printf("gf_probe: [%u] gid=%u fid=%u\n",
					       ei, get_u32(p + 100 + ei * 4),
					       get_u32(p + 140 + ei * 4));
				if (wait_auth && cnt == 0) {
					printf("gf_probe: AUTH_NO_MATCH status=1006 count=0\n");
					Object_RELEASE_IF(memObj);
					ret = 10;
					break;
				}
			}
		}

		if (r && !ret)
			ret = 4;

		Object_RELEASE_IF(memObj);
		if (handoff && k == ncmds - 1 &&
		    (!got_challenge || handoff_challenge(challenge))) {
			ret = 5;
			break;
		}
		if (model_run && (r || rsp_out_len < 8 || get_u32(rsp_out) ||
				       get_u32(rsp_out + 4))) {
			ret = 4;
			break;
		}
		token++;
	}

	if (!ret && irq_secs > 0 && gf_fd >= 0) {
		memset(&irq_state, 0, sizeof(irq_state));
		irq_state.app = app;
		irq_state.rootEnv = rootEnv;
		irq_state.is64 = is64;
		irq_state.token = token;
		irq_state.mem_size = (uint32_t)mem_req;
		irq_state.gf_fd = gf_fd;
		irq_state.auto_save = auto_save;
		irq_state.wait_auth = wait_auth;
		gf_irq_session(&irq_state, gf_fd, irq_secs);
		if (auto_save || wait_auth) {
			if (irq_state.done == 1)
				ret = 0;
			else if (irq_state.done == -1)
				ret = 10;
			else if (irq_state.done == -2)
				ret = 7;
			else if (irq_state.done == -3)
				ret = 11;
			else
				ret = 6;
		}
	}

	if (hold_secs > 0) {
		printf("gf_probe: holding TA loaded %d s (query diagnostics now)\n",
		       hold_secs);
		fflush(stdout);
		sleep(hold_secs);
	}

unload:
	scrub_mem(km_rsp, sizeof(km_rsp));
	scrub_mem(challenge, sizeof(challenge));
	for (k = 0; k < ncmds; k++) {
		if (cmds[k].use_km || cmds[k].use_hat)
			scrub_mem(cmds[k].payload, sizeof(cmds[k].payload));
	}
	if (do_unload) {
		r = compat_unload(app);
		printf("gf_probe: unload ret=%d (0x%x)\n", r, (unsigned)r);
	}

	Object_RELEASE_IF(app);
	Object_RELEASE_IF(loader);
	Object_RELEASE_IF(clientEnv);
	Object_RELEASE_IF(rootEnv);
	if (gf_fd >= 0) {
		ioctl(gf_fd, GF_IOC_DISABLE_POWER);
		close(gf_fd);
		printf("gf_probe: fingerprint device closed\n");
	}
	if (need_hat)
		gk_close();

	printf("gf_probe: DONE ret=%d\n", ret);

	return ret;
}
