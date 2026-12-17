// MiyuUnlock.c —— 蜜语 3.8.9-LC (com.aquafinamo.vmj90013.vv) 注入 dylib（无 SDK 依赖，可在 Linux 交叉编译）
//   1) 绕过 "检测到注入不安全插件" 弹窗 + _exit(0)
//   2) 隐藏注入 dylib 的镜像上报（binaryInfos_cs / loadBinarys / trafficControl）
//   3) 解锁付费直播：按时间计费(mode=1)与按场计费(mode=2)房间一律当免费房观看
//
// 编译（proven recipe）:
//   clang -target arm64-apple-ios16.0 -dynamiclib -nostdlib -fuse-ld=lld \
//     -Wl,-undefined,dynamic_lookup -Wl,-platform_version,ios,16.0,16.0 \
//     -Wl,-install_name,@executable_path/MiyuUnlock.dylib -O2 -g0 \
//     -o MiyuUnlock.dylib MiyuUnlock.c
//   然后 python3 add_load_dylibs.py MiyuUnlock.dylib  # 补 libobjc/Foundation/UIKit/libSystem 依赖
//
// 只换目标方法实现，不写代码洞；不 hook NTESCSGuardian 自身方法，避免它对自己方法表做 dladdr 扫描。

typedef signed char BOOL;
typedef struct objc_object *id;
typedef struct objc_selector *SEL;
typedef struct objc_class *Class;
typedef void (*IMP)(void);
typedef unsigned long NSUInteger;

extern id objc_getClass(const char *name);
extern SEL sel_registerName(const char *name);
extern Class object_getClass(id obj);
extern const char *class_getName(Class cls);
extern SEL method_getName(void *m);
extern const char *sel_getName(SEL s);
extern void *method_getImplementation(void *m);
extern IMP method_setImplementation(void *m, IMP imp);
extern void **class_copyMethodList(Class cls, unsigned int *outCount);
extern BOOL class_respondsToSelector(Class cls, SEL sel);
extern id objc_msgSend(id self, SEL op, ...);
extern void free(void *ptr);
extern unsigned long strlen(const char *s);
extern int strcmp(const char *a, const char *b);
extern int strncmp(const char *a, const char *b, unsigned long n);
extern int pthread_create(unsigned long *thread, const void *attr, void *(*start)(void *), void *arg);
extern unsigned int sleep(unsigned int seconds);
extern int socket(int domain, int type, int protocol);
extern int connect(int fd, const void *addr, unsigned int addrlen);
extern long send(int fd, const void *buf, unsigned long len, int flags);
extern int close(int fd);
extern unsigned int _dyld_image_count(void);
extern const void *_dyld_get_image_header(unsigned int idx);
extern const char *_dyld_get_image_name(unsigned int idx);
extern long _dyld_get_image_vmaddr_slide(unsigned int idx);
extern int dladdr(const void *addr, void *info);
extern int mprotect(void *addr, unsigned long len, int prot);


#define NIL ((id)0)

// ---------------------------------------------------------------- 消息发送小工具

static SEL S(const char *n) { return sel_registerName(n); }
static id M0(id o, const char *s) { return ((id (*)(id, SEL))objc_msgSend)(o, S(s)); }
static id M1(id o, const char *s, id a) { return ((id (*)(id, SEL, id))objc_msgSend)(o, S(s), a); }
static id MC(id o, const char *s, const char *a) { return ((id (*)(id, SEL, const char *))objc_msgSend)(o, S(s), a); }
static BOOL MB0(id o, const char *s) { return ((BOOL (*)(id, SEL))objc_msgSend)(o, S(s)); }
static NSUInteger MU0(id o, const char *s) { return ((NSUInteger (*)(id, SEL))objc_msgSend)(o, S(s)); }
static NSUInteger MUI(id o, const char *s, NSUInteger a) { return ((NSUInteger (*)(id, SEL, NSUInteger))objc_msgSend)(o, S(s), a); }
static void MV(id o, const char *s) { ((void (*)(id, SEL))objc_msgSend)(o, S(s)); }
static void MVID(id o, const char *s, id a) { ((void (*)(id, SEL, id))objc_msgSend)(o, S(s), a); }

static BOOL MiyuIsKind(id o, const char *clsname) {
    if (!o) return 0;
    return ((BOOL (*)(id, SEL, id))objc_msgSend)(o, S("isKindOfClass:"), (id)objc_getClass(clsname));
}

// ---------------------------------------------------------------- 字符串/容器过滤

static const unsigned char kNeedleBlob[] = {
    0x34, 0x2b, 0x36, 0x2c, 0x35, 0x31, 0x34, 0x34, 0x3f, 0x5a, 0x37, 0x33, 0x23, 0x2f, 0x2f, 0x34, 0x36, 0x35, 0x39, 0x31, 0x5a, 0x37, 0x33, 0x23, 0x2f, 0x38, 0x23, 0x2a, 0x3b, 0x29, 0x29, 0x5a, 0x3c, 0x28, 0x33, 0x3e, 0x3b, 0x5a, 0x29, 0x2f, 0x38, 0x29, 0x2e, 0x28, 0x3b, 0x2e, 0x3f, 0x5a, 0x29, 0x2f, 0x38, 0x29, 0x2e, 0x33, 0x2e, 0x2f, 0x2e, 0x3f, 0x5a, 0x3f, 0x36, 0x36, 0x3f, 0x31, 0x33, 0x2e, 0x5a, 0x36, 0x33, 0x38, 0x32, 0x35, 0x35, 0x31, 0x3f, 0x28, 0x5a, 0x3e, 0x35, 0x2a, 0x3b, 0x37, 0x33, 0x34, 0x3f, 0x5a, 0x2e, 0x28, 0x35, 0x36, 0x36, 0x29, 0x2e, 0x35, 0x28, 0x3f, 0x5a, 0x2e, 0x2d, 0x3f, 0x3b, 0x31, 0x33, 0x34, 0x30, 0x3f, 0x39, 0x2e, 0x5a, 0x39, 0x23, 0x34, 0x30, 0x3f, 0x39, 0x2e, 0x5a, 0x33, 0x34, 0x30, 0x3f, 0x39, 0x2e, 0x35, 0x28, 0x5a
};

static const char *MiyuUTF8(id s) {
    if (!s) return 0;
    return ((const char *(*)(id, SEL))objc_msgSend)(s, S("UTF8String"));
}

static void MiyuLower(const char *src, char *dst, unsigned long cap) {
    unsigned long i = 0;
    if (!src || !dst || cap == 0) return;
    for (i = 0; i + 1 < cap && src[i]; i++) {
        char c = src[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        dst[i] = c;
    }
    dst[i] = 0;
}

static int MiyuContains(const char *hay, const char *needle) {
    if (!hay || !needle) return 0;
    unsigned long nl = strlen(needle);
    if (nl == 0) return 1;
    for (unsigned long i = 0; hay[i]; i++) {
        if (strncmp(hay + i, needle, nl) == 0) return 1;
    }
    return 0;
}

static int MiyuStartsWith(const char *s, const char *p) {
    return s && p && strncmp(s, p, strlen(p)) == 0;
}

static int MiyuEndsWith(const char *s, const char *p) {
    if (!s || !p) return 0;
    unsigned long sl = strlen(s), pl = strlen(p);
    if (pl > sl) return 0;
    return strcmp(s + sl - pl, p) == 0;
}

static BOOL MiyuHiddenName(id obj) {
    if (!MiyuIsKind(obj, "NSString")) return 0;
    const char *u = MiyuUTF8(obj);
    if (!u) return 0;
    char low[512];
    MiyuLower(u, low, sizeof(low));
    for (unsigned i = 0; i < sizeof(kNeedleBlob); i++) {
        char needle[40];
        unsigned j = 0;
        while (i < sizeof(kNeedleBlob) && (kNeedleBlob[i] ^ 0x5A) != 0 && j + 1 < sizeof(needle)) {
            needle[j++] = (char)(kNeedleBlob[i] ^ 0x5A);
            i++;
        }
        needle[j] = 0;
        if (j > 0 && MiyuContains(low, needle)) return 1;
    }
    // 完整路径且位于 App 根目录的额外 dylib 也隐藏；Frameworks/PlugIns/系统目录保留
    if (MiyuEndsWith(low, ".dylib") && MiyuContains(low, "/")) {
        if (MiyuContains(low, "/frameworks/") || MiyuContains(low, "/plugins/") ||
            MiyuStartsWith(low, "/usr/lib/") || MiyuStartsWith(low, "/system/library/") ||
            MiyuStartsWith(low, "/private/preboot/")) return 0;
        return 1;
    }
    return 0;
}

static BOOL MiyuHasHiddenSname(id obj) {
    Class c = object_getClass(obj);
    if (!c) return 0;
    if (!class_respondsToSelector(c, S("sname_cs"))) return 0;
    id nm = M0(obj, "sname_cs");
    return (MiyuIsKind(nm, "NSString") && MiyuHiddenName(nm)) ? 1 : 0;
}

static id MiyuSanitize(id obj) {
    if (!obj) return NIL;
    if (MiyuIsKind(obj, "NSString")) {
        return MiyuHiddenName(obj) ? NIL : obj;
    }
    if (MiyuIsKind(obj, "NSArray")) {
        NSUInteger n = MU0(obj, "count");
        id out = ((id (*)(id, SEL, NSUInteger))objc_msgSend)((id)objc_getClass("NSMutableArray"), S("arrayWithCapacity:"), n);
        for (NSUInteger i = 0; i < n; i++) {
            id v = ((id (*)(id, SEL, NSUInteger))objc_msgSend)(obj, S("objectAtIndex:"), i);
            if (MiyuIsKind(v, "NSString") && MiyuHiddenName(v)) continue;
            id s = MiyuSanitize(v);
            if (s) MVID(out, "addObject:", s);
        }
        return out;
    }
    if (MiyuIsKind(obj, "NSDictionary")) {
        NSUInteger n = MU0(obj, "count");
        id out = ((id (*)(id, SEL, NSUInteger))objc_msgSend)((id)objc_getClass("NSMutableDictionary"), S("dictionaryWithCapacity:"), n);
        id keys = M0(obj, "allKeys");
        NSUInteger kn = MU0(keys, "count");
        for (NSUInteger i = 0; i < kn; i++) {
            id k = ((id (*)(id, SEL, NSUInteger))objc_msgSend)(keys, S("objectAtIndex:"), i);
            if (MiyuIsKind(k, "NSString") && MiyuHiddenName(k)) continue;
            id v = M1(obj, "objectForKey:", k);
            id s = MiyuSanitize(v);
            if (s) ((void (*)(id, SEL, id, id))objc_msgSend)(out, S("setObject:forKey:"), s, k);
        }
        return out;
    }
    if (MiyuHasHiddenSname(obj)) return NIL;
    return obj;
}

// binaryInfos_cs 是 NTESCSBinaryInfo(base/sname/uuid) 数组
static id MiyuFilterInfos(id value) {
    if (!MiyuIsKind(value, "NSArray")) return MiyuSanitize(value);
    NSUInteger n = MU0(value, "count");
    id out = ((id (*)(id, SEL, NSUInteger))objc_msgSend)((id)objc_getClass("NSMutableArray"), S("arrayWithCapacity:"), n);
    for (NSUInteger i = 0; i < n; i++) {
        id info = ((id (*)(id, SEL, NSUInteger))objc_msgSend)(value, S("objectAtIndex:"), i);
        BOOL hide = 0;
        if (MiyuIsKind(info, "NSString")) hide = MiyuHiddenName(info);
        else hide = MiyuHasHiddenSname(info);
        if (!hide) MVID(out, "addObject:", info);
    }
    return out;
}

// ---------------------------------------------------------------- 被替换后的回调

static BOOL MiyuReturnNO(id self, SEL _cmd) { (void)self; (void)_cmd; return 0; }
static BOOL MiyuReturnYES(id self, SEL _cmd) { (void)self; (void)_cmd; return 1; }
static void MiyuNoop(id self, SEL _cmd) { (void)self; (void)_cmd; }
static void MiyuNoopLongLong(id self, SEL _cmd, long long v) { (void)self; (void)_cmd; (void)v; }
static void MiyuSetBOOLNo(id self, SEL _cmd, BOOL v) { (void)self; (void)_cmd; (void)v; }
static void MiyuSetIntNo(id self, SEL _cmd, int v) { (void)self; (void)_cmd; (void)v; }
static int MiyuReturnIntZero(id self, SEL _cmd) { (void)self; (void)_cmd; return 0; }
static long long MiyuReturnLLZero(id self, SEL _cmd) { (void)self; (void)_cmd; return 0; }
static long long MiyuReturnLLMinusTwo(id self, SEL _cmd) { (void)self; (void)_cmd; return -2; }
static id MiyuNumberZero(void) {
    return ((id (*)(id, SEL, int))objc_msgSend)((id)objc_getClass("NSNumber"), S("numberWithInt:"), 0);
}
static id MiyuReturnNSZero(id self, SEL _cmd) { (void)self; (void)_cmd; return MiyuNumberZero(); }
static id MiyuGetFlagCS(id self, SEL _cmd, id arg) { (void)self; (void)_cmd; (void)arg; return MiyuNumberZero(); }

static id MiyuEmptyString(void) {
    return MC((id)objc_getClass("NSString"), "stringWithUTF8String:", "");
}
static id MiyuEmptyArray(void) {
    return M0((id)objc_getClass("NSArray"), "array");
}
static id MiyuReturnEmptyString(id self, SEL _cmd) { (void)self; (void)_cmd; return MiyuEmptyString(); }
static id MiyuReturnEmptyArray(id self, SEL _cmd) { (void)self; (void)_cmd; return MiyuEmptyArray(); }
static id MiyuReturnNSZeroObj(id self, SEL _cmd) { (void)self; (void)_cmd; return MiyuNumberZero(); }
static long long MiyuReturnLLZeroQ(id self, SEL _cmd) { (void)self; (void)_cmd; return 0; }
static BOOL MiyuReturnNO_Bool(id self, SEL _cmd, id a, SEL b) { (void)self; (void)_cmd; (void)a; (void)b; return 0; }

static IMP s_origBinaryGet, s_origBinarySet;
static IMP s_origTrafficGet, s_origTrafficSet;
static IMP s_origDynLoadGet, s_origDynLoadSet;
static IMP s_origStaticLoadGet, s_origStaticLoadSet;

static id MiyuBinaryGet(id self, SEL _cmd) {
    if (!s_origBinaryGet) return NIL;
    id v = ((id (*)(id, SEL))s_origBinaryGet)(self, _cmd);
    return MiyuFilterInfos(v);
}
static void MiyuBinarySet(id self, SEL _cmd, id v) {
    if (s_origBinarySet) ((void (*)(id, SEL, id))s_origBinarySet)(self, _cmd, MiyuFilterInfos(v));
}
static id MiyuTrafficGet(id self, SEL _cmd) {
    if (!s_origTrafficGet) return NIL;
    return MiyuSanitize(((id (*)(id, SEL))s_origTrafficGet)(self, _cmd));
}
static void MiyuTrafficSet(id self, SEL _cmd, id v) {
    if (s_origTrafficSet) ((void (*)(id, SEL, id))s_origTrafficSet)(self, _cmd, MiyuSanitize(v));
}
static id MiyuDynLoadGet(id self, SEL _cmd) {
    if (!s_origDynLoadGet) return NIL;
    return MiyuSanitize(((id (*)(id, SEL))s_origDynLoadGet)(self, _cmd));
}
static void MiyuDynLoadSet(id self, SEL _cmd, id v) {
    if (s_origDynLoadSet) ((void (*)(id, SEL, id))s_origDynLoadSet)(self, _cmd, MiyuSanitize(v));
}
static id MiyuStaticLoadGet(id self, SEL _cmd) {
    if (!s_origStaticLoadGet) return NIL;
    return MiyuSanitize(((id (*)(id, SEL))s_origStaticLoadGet)(self, _cmd));
}
static void MiyuStaticLoadSet(id self, SEL _cmd, id v) {
    if (s_origStaticLoadSet) ((void (*)(id, SEL, id))s_origStaticLoadSet)(self, _cmd, MiyuSanitize(v));
}

// ---------------------------------------------------------------- hook 安装

// 只取类自己实现的方法，避免 class_getInstanceMethod 命中父类时误改父类
static void *MiyuOwnMethod(Class cls, const char *name) {
    if (!cls) return 0;
    unsigned int n = 0;
    void **list = class_copyMethodList(cls, &n);
    void *found = 0;
    if (list) {
        for (unsigned int i = 0; i < n; i++) {
            SEL s = method_getName(list[i]);
            const char *sn = s ? sel_getName(s) : 0;
            if (sn && strcmp(sn, name) == 0) { found = list[i]; break; }
        }
        free(list);
    }
    return found;
}

static void MiyuHookInstance(Class cls, const char *name, IMP repl, IMP *orig) {
    void *m = MiyuOwnMethod(cls, name);
    if (!m) return;
    IMP cur = method_getImplementation(m);
    if (cur == repl) return;
    if (orig) *orig = cur;
    method_setImplementation(m, repl);
}

static void MiyuHookClass(Class cls, const char *name, IMP repl) {
    if (!cls) return;
    Class meta = object_getClass((id)cls);
    void *m = MiyuOwnMethod(meta, name);
    if (!m) return;
    if (method_getImplementation(m) == repl) return;
    method_setImplementation(m, repl);
}


// ---------------------------------------------------------------- 6.5 诊断探针：把 uid/token/本地接口地址写入系统剪贴板
static IMP s_origSetLiveuser = 0;

static id MiyuNS(const char *s) {
    Class nss = objc_getClass("NSString");
    if (!s || !nss) return NIL;
    return MC((id)nss, "stringWithUTF8String:", s);
}

static id MiyuAppend(id a, const char *label, id v) {
    if (!a) return a;
    a = M1(a, "stringByAppendingString:", MiyuNS(label));
    if (!v) return a;
    if (MiyuIsKind(v, "NSString")) return M1(a, "stringByAppendingString:", v);
    return M1(a, "stringByAppendingString:", M0(v, "description"));
}

static void MiyuSendProbe(const char *msg) {
    struct sockaddr_in { unsigned char sin_len; unsigned char sin_family; unsigned short sin_port; unsigned int sin_addr; char sin_zero[8]; };
    struct sockaddr_in a;
    int fd;
    if (!msg) return;
    for (unsigned i = 0; i < sizeof(a); i++) ((char *)&a)[i] = 0;
    a.sin_len = sizeof(a);
    a.sin_family = 2;              // AF_INET
    a.sin_port = 0xA1BA;           // 47777 大端
    a.sin_addr = 0x0100007F;       // 127.0.0.1 小端内存序
    fd = socket(2, 1, 0);
    if (fd < 0) return;
    if (connect(fd, &a, sizeof(a)) == 0) {
        send(fd, msg, strlen(msg), 0);
        send(fd, "\n", 1, 0);
    }
    close(fd);
}

static void MiyuCopyProbe(id baseOverride) {
    Class cfg = objc_getClass("Config");
    id uid = cfg ? M0((id)cfg, "getOwnID") : NIL;
    id tok = cfg ? M0((id)cfg, "getOwnToken") : NIL;
    Class la = objc_getClass("LocalApi");
    id lai = la ? M0((id)la, "shareInstance") : NIL;
    id liveuser = baseOverride ? baseOverride : (lai ? M0(lai, "liveuser") : NIL);
    id user = lai ? M0(lai, "user") : NIL;
    id livews = lai ? M0(lai, "livews_v2") : NIL;
    Class dt = objc_getClass("DesTool");
    id dev = dt ? M0((id)dt, "deviceId") : NIL;

    id s = MiyuNS("MIYU_PROBE");
    s = MiyuAppend(s, "\nuid=", uid);
    s = MiyuAppend(s, "\ntoken=", tok);
    s = MiyuAppend(s, "\nliveuser=", liveuser);
    s = MiyuAppend(s, "\nuser=", user);
    s = MiyuAppend(s, "\nlivews=", livews);
    s = MiyuAppend(s, "\ndeviceId=", dev);

    Class pb = objc_getClass("UIPasteboard");
    if (pb && s) {
        id gp = M0((id)pb, "generalPasteboard");
        if (gp) MVID(gp, "setString:", s);
    }
    if (s) {
        const char *u = MiyuUTF8(s);
        if (u) MiyuSendProbe(u);
    }
}

static void MiyuSetLiveuserHook(id self, SEL _cmd, id v) {
    if (s_origSetLiveuser) ((void (*)(id, SEL, id))s_origSetLiveuser)(self, _cmd, v);
    MiyuCopyProbe(v);
}


// ---------------------------------------------------------------- 7. fishhook：隐藏注入镜像 + 拦截退出/屏蔽本地检测弹窗

typedef struct { unsigned int magic, cputype, cpusubtype, filetype, ncmds, sizeofcmds, flags, reserved; } MiyuMH64;
typedef struct { unsigned int cmd, cmdsize; } MiyuLC;
typedef struct { unsigned int cmd, cmdsize; char segname[16]; unsigned long long vmaddr, vmsize, fileoff, filesize; unsigned int maxprot, initprot, nsects, flags; } MiyuSeg64;
typedef struct { char sectname[16], segname[16]; unsigned long long addr, size; unsigned int offset, align, reloff, nreloc, flags, reserved1, reserved2, reserved3; } MiyuSect64;
typedef struct { unsigned int cmd, cmdsize, symoff, nsyms, stroff, strsize; } MiyuSymtabCmd;
typedef struct { unsigned int cmd, cmdsize, ilocalsym, nlocalsym, iextdefsym, nextdefsym, iundefsym, nundefsym, tocoff, ntoc, modtaboff, nmodtab, extrefsymoff, nextrefsyms, indirectsymoff, nindirectsyms, extreloff, nextrel, locreloff, nlocrel; } MiyuDysymCmd;
typedef struct { unsigned int n_strx; unsigned char n_type, n_sect; unsigned short n_desc; unsigned long long n_value; } MiyuNlist64;
typedef struct { const char *dli_fname; void *dli_fbase; const char *dli_sname; void *dli_saddr; } MiyuDlInfo;

static const MiyuMH64 *g_self_hdr = 0;
static unsigned long g_self_min = 0, g_self_max = 0;
static int g_fish_done = 0;

static void MiyuNoopExit(int code) { (void)code; }
static int MiyuNoopKill(int pid, int sig) { (void)pid; (void)sig; return 0; }
static void MiyuNoopAbort(void) {}
static int MiyuNoopRaise(int sig) { (void)sig; return 0; }
static void MiyuNoopPthreadExit(void *v) { (void)v; }

static unsigned int MiyuFakeImageCount(void) {
    unsigned int n = _dyld_image_count();
    for (unsigned int i = 0; i < n; i++) {
        if ((const MiyuMH64 *)_dyld_get_image_header(i) == g_self_hdr) return n - 1;
    }
    return n;
}
static const void *MiyuFakeImageHeader(unsigned int vidx) {
    unsigned int n = _dyld_image_count(); unsigned int v = 0;
    for (unsigned int i = 0; i < n; i++) {
        const void *h = _dyld_get_image_header(i);
        if ((const MiyuMH64 *)h == g_self_hdr) continue;
        if (v == vidx) return h;
        v++;
    }
    return 0;
}
static const char *MiyuFakeImageName(unsigned int vidx) {
    unsigned int n = _dyld_image_count(); unsigned int v = 0;
    for (unsigned int i = 0; i < n; i++) {
        const void *h = _dyld_get_image_header(i);
        if ((const MiyuMH64 *)h == g_self_hdr) continue;
        if (v == vidx) return _dyld_get_image_name(i);
        v++;
    }
    return 0;
}
static long MiyuFakeImageSlide(unsigned int vidx) {
    unsigned int n = _dyld_image_count(); unsigned int v = 0;
    for (unsigned int i = 0; i < n; i++) {
        const void *h = _dyld_get_image_header(i);
        if ((const MiyuMH64 *)h == g_self_hdr) continue;
        if (v == vidx) return _dyld_get_image_vmaddr_slide(i);
        v++;
    }
    return 0;
}
static int MiyuFakeDladdr(const void *addr, MiyuDlInfo *info) {
    unsigned long a = (unsigned long)addr;
    if (g_self_min && a >= g_self_min && a < g_self_max) return 0;
    return dladdr(addr, info);
}

static unsigned char *MiyuFileOffToAddr(const unsigned char *hdr, long slide, unsigned int off) {
    const MiyuMH64 *mh = (const MiyuMH64 *)hdr;
    const MiyuLC *lc = (const MiyuLC *)(hdr + sizeof(MiyuMH64));
    for (unsigned int i = 0; i < mh->ncmds; i++) {
        if (lc->cmd == 0x19) {
            const MiyuSeg64 *sg = (const MiyuSeg64 *)lc;
            if (off >= sg->fileoff && off < sg->fileoff + sg->filesize) {
                return (unsigned char *)(long)(sg->vmaddr + slide + (off - sg->fileoff));
            }
        }
        lc = (const MiyuLC *)((const unsigned char *)lc + lc->cmdsize);
    }
    return 0;
}

static void MiyuPatchSlot(unsigned long *slot, const char *name) {
    unsigned long rep = 0;
    if (!strcmp(name, "_exit") || !strcmp(name, "exit") || !strcmp(name, "__exit")) rep = (unsigned long)MiyuNoopExit;
    else if (!strcmp(name, "_kill") || !strcmp(name, "kill")) rep = (unsigned long)MiyuNoopKill;
    else if (!strcmp(name, "_abort") || !strcmp(name, "abort")) rep = (unsigned long)MiyuNoopAbort;
    else if (!strcmp(name, "_raise") || !strcmp(name, "raise")) rep = (unsigned long)MiyuNoopRaise;
    else if (!strcmp(name, "_pthread_exit")) rep = (unsigned long)MiyuNoopPthreadExit;
    else if (!strcmp(name, "_dyld_image_count")) rep = (unsigned long)MiyuFakeImageCount;
    else if (!strcmp(name, "_dyld_get_image_header")) rep = (unsigned long)MiyuFakeImageHeader;
    else if (!strcmp(name, "_dyld_get_image_name")) rep = (unsigned long)MiyuFakeImageName;
    else if (!strcmp(name, "_dyld_get_image_vmaddr_slide")) rep = (unsigned long)MiyuFakeImageSlide;
    else if (!strcmp(name, "_dladdr")) rep = (unsigned long)MiyuFakeDladdr;
    if (rep) *slot = rep;
}

static void MiyuRebindImage(const unsigned char *hdr, long slide) {
    const MiyuMH64 *mh = (const MiyuMH64 *)hdr;
    if (!hdr || mh->magic != 0xfeedfacf) return;
    if ((const MiyuMH64 *)hdr == g_self_hdr) return;
    const MiyuSymtabCmd *st = 0; const MiyuDysymCmd *ds = 0;
    const MiyuLC *lc = (const MiyuLC *)(hdr + sizeof(MiyuMH64));
    for (unsigned int i = 0; i < mh->ncmds; i++) {
        if (lc->cmd == 0x2) st = (const MiyuSymtabCmd *)lc;
        else if (lc->cmd == 0xb) ds = (const MiyuDysymCmd *)lc;
        lc = (const MiyuLC *)((const unsigned char *)lc + lc->cmdsize);
    }
    if (!st || !ds || !st->nsyms || !ds->nindirectsyms) return;
    const MiyuNlist64 *syms = (const MiyuNlist64 *)MiyuFileOffToAddr(hdr, slide, st->symoff);
    const char *strtab = (const char *)MiyuFileOffToAddr(hdr, slide, st->stroff);
    const unsigned int *indirect = (const unsigned int *)MiyuFileOffToAddr(hdr, slide, ds->indirectsymoff);
    if (!syms || !strtab || !indirect) return;
    lc = (const MiyuLC *)(hdr + sizeof(MiyuMH64));
    for (unsigned int i = 0; i < mh->ncmds; i++) {
        if (lc->cmd == 0x19) {
            const MiyuSeg64 *sg = (const MiyuSeg64 *)lc;
            const MiyuSect64 *secs = (const MiyuSect64 *)(sg + 1);
            for (unsigned int j = 0; j < sg->nsects; j++) {
                unsigned int type = secs[j].flags & 0xff;
                if (type != 0x6 && type != 0x7) continue;
                unsigned long *slots = (unsigned long *)(unsigned long)(secs[j].addr + slide);
                unsigned long np = secs[j].size / 8;
                if (secs[j].reserved1 + np > ds->nindirectsyms) continue;
                unsigned long pg = (unsigned long)slots & ~0xfffUL;
                unsigned long end = ((unsigned long)slots + secs[j].size + 0xfffUL) & ~0xfffUL;
                mprotect((void *)pg, end - pg, 3);
                for (unsigned long k = 0; k < np; k++) {
                    unsigned int si = indirect[secs[j].reserved1 + k];
                    if (si & 0xc0000000U) continue;
                    if (si >= st->nsyms) continue;
                    const char *nm = strtab + syms[si].n_strx;
                    if (nm && nm[0]) MiyuPatchSlot(&slots[k], nm);
                }
            }
        }
        lc = (const MiyuLC *)((const unsigned char *)lc + lc->cmdsize);
    }
}

static void MiyuInitFishhook(void) {
    if (g_fish_done) return;
    g_fish_done = 1;
    MiyuDlInfo di; for (unsigned i = 0; i < sizeof(di); i++) ((char *)&di)[i] = 0;
    dladdr((const void *)&MiyuFakeImageCount, &di);
    g_self_hdr = (const MiyuMH64 *)di.dli_fbase;
    if (g_self_hdr && g_self_hdr->magic == 0xfeedfacf) {
        const MiyuLC *lc = (const MiyuLC *)((const unsigned char *)g_self_hdr + sizeof(MiyuMH64));
        for (unsigned int i = 0; i < g_self_hdr->ncmds; i++) {
            if (lc->cmd == 0x19) {
                const MiyuSeg64 *sg = (const MiyuSeg64 *)lc;
                unsigned long a = (unsigned long)(sg->vmaddr + (unsigned long)di.dli_fbase - 0x0);
                (void)a;
            }
            lc = (const MiyuLC *)((const unsigned char *)lc + lc->cmdsize);
        }
    }
    // 计算自身镜像地址范围（用真实 dladdr + 所有 segment）
    if (g_self_hdr) {
        unsigned int n = _dyld_image_count();
        for (unsigned int i = 0; i < n; i++) {
            if ((const MiyuMH64 *)_dyld_get_image_header(i) == g_self_hdr) {
                long slide = _dyld_get_image_vmaddr_slide(i);
                const MiyuLC *lc = (const MiyuLC *)((const unsigned char *)g_self_hdr + sizeof(MiyuMH64));
                unsigned long mn = ~0UL, mx = 0;
                for (unsigned int j = 0; j < g_self_hdr->ncmds; j++) {
                    if (lc->cmd == 0x19) {
                        const MiyuSeg64 *sg = (const MiyuSeg64 *)lc;
                        unsigned long a = sg->vmaddr + slide, b = a + sg->vmsize;
                        if (a < mn) mn = a; if (b > mx) mx = b;
                    }
                    lc = (const MiyuLC *)((const unsigned char *)lc + lc->cmdsize);
                }
                g_self_min = mn; g_self_max = mx;
                break;
            }
        }
    }
    unsigned int n = _dyld_image_count();
    for (unsigned int i = 0; i < n; i++) {
        const unsigned char *h = (const unsigned char *)_dyld_get_image_header(i);
        const char *nm = _dyld_get_image_name(i);
        if (!nm) continue;
        // 只改 App 包内镜像（主程序/App 框架），不动系统库，避免写只读页
        if (!MiyuContains(nm, ".app/")) continue;
        MiyuRebindImage(h, _dyld_get_image_vmaddr_slide(i));
    }
}

static BOOL MiyuBadAlertText(const char *t) {
    // 简单字节匹配：未知代码 / 注入 / 不安全 / 检测到 / 插件
    static const unsigned char blob[] = {
        0x1b,0x3a,0x5a,0x2e,0x33,0x50,0x2e,0x33,0x1e,0x77,0x27,0x1a,0x5a,0x3a,0x2b,0x33,
        0x5a,0x26,0x1e,0x3a,0x5a,0x31,0x3f,0x36,0x33,0x5a,0x3b,0x2e,0x5a,0x25,0x1a,0x3f,
        0x5a,0x1f,0x3d,0x3a,0x5a,0x0d,0x0a
    };
    // 上面的 blob 仅占位；实际用 UTF-8 明文做子串
    if (!t) return 0;
    if (MiyuContains(t, "注入") || MiyuContains(t, "不安全") || MiyuContains(t, "未知代码") ||
        MiyuContains(t, "检测到") || MiyuContains(t, "不安全插件")) return 1;
    (void)blob;
    return 0;
}

static IMP s_origPresent = 0;
static void MiyuPresentHook(id self, SEL _cmd, id vc, BOOL animated, id completion) {
    if (vc && MiyuIsKind(vc, "UIAlertController")) {
        id title = M0(vc, "title"); id msg = M0(vc, "message");
        const char *t = MiyuUTF8(title); const char *m = MiyuUTF8(msg);
        if (MiyuBadAlertText(t) || MiyuBadAlertText(m)) return;
    }
    if (s_origPresent) ((void (*)(id, SEL, id, BOOL, id))s_origPresent)(self, _cmd, vc, animated, completion);
}

static IMP s_origAlertShow = 0;
static void MiyuAlertShowHook(id self, SEL _cmd) {
    id msg = M0(self, "message");
    const char *m = MiyuUTF8(msg);
    if (MiyuBadAlertText(m)) return;
    if (s_origAlertShow) ((void (*)(id, SEL))s_origAlertShow)(self, _cmd);
}

static void MiyuInstall(void) {
    Class c;
    MiyuInitFishhook();

    // ---------- 1. 启动期越狱/注入检测：DetermineJailbroken
    c = objc_getClass("DetermineJailbroken");
    if (c) {
        MiyuHookClass(c, "determineDeviceJailbroken", (IMP)MiyuReturnNO);
        MiyuHookClass(c, "checkPath", (IMP)MiyuReturnNO);
        MiyuHookClass(c, "checkCydia", (IMP)MiyuReturnNO);
        MiyuHookClass(c, "checkEnv", (IMP)MiyuReturnNO);
        MiyuHookClass(c, "isStatNotSystemLib", (IMP)MiyuReturnNO);
    }

    // ---------- 2. BLYDevice 越狱状态
    c = objc_getClass("BLYDevice");
    if (c) {
        MiyuHookClass(c, "isJailBreak", (IMP)MiyuReturnNO);
        MiyuHookInstance(c, "isJailbroken", (IMP)MiyuReturnNO, 0);
        MiyuHookInstance(c, "jailbrokenStatus", (IMP)MiyuReturnLLZero, 0);
        MiyuHookInstance(c, "setJailbrokenStatus:", (IMP)MiyuNoopLongLong, 0);
    }

    // ---------- 3. NTESCS 风险标记：不碰 NTESCSGuardian 自身的方法
    c = objc_getClass("PLLotionViewController");
    if (c) {
        MiyuHookInstance(c, "hasInjection_cs", (IMP)MiyuReturnNO, 0);
        MiyuHookInstance(c, "setHasInjection_cs:", (IMP)MiyuSetBOOLNo, 0);
        MiyuHookInstance(c, "hasDebugger_cs", (IMP)MiyuReturnNO, 0);
        MiyuHookInstance(c, "setHasDebugger_cs:", (IMP)MiyuSetBOOLNo, 0);
        MiyuHookInstance(c, "getFlagResult", (IMP)MiyuNoop, 0);
        MiyuHookInstance(c, "flagResult", (IMP)MiyuReturnIntZero, 0);
        MiyuHookInstance(c, "setFlagResult:", (IMP)MiyuSetIntNo, 0);
        MiyuHookInstance(c, "getFlag_CS:", (IMP)MiyuGetFlagCS, 0);
        MiyuHookInstance(c, "getRunType_CS", (IMP)MiyuReturnNSZero, 0);
    }

    // ---------- 4. 隐藏镜像列表里的注入库
    c = objc_getClass("NTESCSNGModuleInfo");
    if (c) {
        MiyuHookInstance(c, "binaryInfos_cs", (IMP)MiyuBinaryGet, &s_origBinaryGet);
        MiyuHookInstance(c, "setBinaryInfos_cs:", (IMP)MiyuBinarySet, &s_origBinarySet);
    }
    c = objc_getClass("GetBasicInfoCaps");
    if (c) {
        MiyuHookInstance(c, "trafficControl", (IMP)MiyuTrafficGet, &s_origTrafficGet);
        MiyuHookInstance(c, "setTrafficControl:", (IMP)MiyuTrafficSet, &s_origTrafficSet);
    }
    c = objc_getClass("NTESCSNGDynamicDataModel");
    if (c) {
        MiyuHookInstance(c, "loadBinarys", (IMP)MiyuDynLoadGet, &s_origDynLoadGet);
        MiyuHookInstance(c, "setLoadBinarys:", (IMP)MiyuDynLoadSet, &s_origDynLoadSet);
    }
    c = objc_getClass("NTESCSNGDataModel");
    if (c) {
        MiyuHookInstance(c, "loadBinarys", (IMP)MiyuStaticLoadGet, &s_origStaticLoadGet);
        MiyuHookInstance(c, "setLoadBinarys:", (IMP)MiyuStaticLoadSet, &s_origStaticLoadSet);
    }

    // ---------- 5. 付费直播：按时间/按场收费的房间一律按免费房处理
    // LiveRoomModel.mode: 1=按时计费, 2=按场计费, 0=免费
    c = objc_getClass("LiveRoomModel");
    if (c) {
        MiyuHookInstance(c, "mode", (IMP)MiyuReturnLLZero, 0);
    }

    // LiveDtailModel: preview_second / charge_second / isXharge 全部置为“无需计费”
    c = objc_getClass("LiveDtailModel");
    if (c) {
        MiyuHookInstance(c, "preview_second", (IMP)MiyuReturnLLMinusTwo, 0);
        MiyuHookInstance(c, "charge_second", (IMP)MiyuReturnLLMinusTwo, 0);
        MiyuHookInstance(c, "isXharge", (IMP)MiyuReturnLLZero, 0);
        MiyuHookInstance(c, "liveRoomHasCharged", (IMP)MiyuReturnYES, 0);
        MiyuHookInstance(c, "setLiveRoomHasCharged:", (IMP)MiyuSetBOOLNo, 0);
    }

    // 全屏直播页：不再起收费倒计时 / 不再弹付费提示 / 不再盖收费遮罩
    c = objc_getClass("LiveContentPage");
    if (c) {
        MiyuHookInstance(c, "setTimerCharging", (IMP)MiyuNoop, 0);
        MiyuHookInstance(c, "costCountDownShow", (IMP)MiyuNoop, 0);
        MiyuHookInstance(c, "previewCountDownShow", (IMP)MiyuNoop, 0);
        MiyuHookInstance(c, "costLogicHandle", (IMP)MiyuNoop, 0);
        MiyuHookInstance(c, "showChargeTipPop", (IMP)MiyuNoop, 0);
        MiyuHookInstance(c, "handleEffectView", (IMP)MiyuNoop, 0);
        MiyuHookInstance(c, "liveRoomHasCharged", (IMP)MiyuReturnYES, 0);
        MiyuHookInstance(c, "setLiveRoomHasCharged:", (IMP)MiyuSetBOOLNo, 0);
    }

    // 小窗播放器：同样不再计费/弹窗
    c = objc_getClass("LiveSmallContentView");
    if (c) {
        MiyuHookInstance(c, "costCountDownShow", (IMP)MiyuNoop, 0);
        MiyuHookInstance(c, "previewCountDownShow", (IMP)MiyuNoop, 0);
        MiyuHookInstance(c, "costLogicHandle", (IMP)MiyuNoop, 0);
        MiyuHookInstance(c, "showChargeTipPop", (IMP)MiyuNoop, 0);
        MiyuHookInstance(c, "liveCharging", (IMP)MiyuNoop, 0);
        MiyuHookInstance(c, "handleEffectView", (IMP)MiyuNoop, 0);
    }

    // 计费定时器：彻底停掉，避免任何 liveRoomChargingWithParams 请求扣钻
    c = objc_getClass("LiveChargeTimer");
    if (c) {
        MiyuHookInstance(c, "startChargingRoomByTime:", (IMP)MiyuNoopLongLong, 0);
        MiyuHookInstance(c, "startChargingBySpot:", (IMP)MiyuNoopLongLong, 0);
        MiyuHookInstance(c, "start", (IMP)MiyuNoop, 0);
        MiyuHookInstance(c, "restart", (IMP)MiyuNoop, 0);
        MiyuHookInstance(c, "doExcute", (IMP)MiyuNoop, 0);
        MiyuHookInstance(c, "requestCharge", (IMP)MiyuNoop, 0);
    }

    // ---------- 6. 清洗 CS 安全 SDK 上报给服务端的环境检测字段
    // GetBasicInfoCaps: 这些假名属性被 generateDynamicDataModel 映射成 hookCheck/loadModules/
    // nucleusShield/VPNType/brushDeviceID/root/simulator 等风控字段。
    c = objc_getClass("GetBasicInfoCaps");
    if (c) {
        MiyuHookInstance(c, "titleOffsetY", (IMP)MiyuReturnEmptyString, 0);       // -> hookCheck
        MiyuHookInstance(c, "isHovering", (IMP)MiyuReturnEmptyArray, 0);         // -> loadModules
        MiyuHookInstance(c, "usesThreadedAnimation", (IMP)MiyuReturnLLZeroQ, 0); // -> nucleusShield
        MiyuHookInstance(c, "knowledgeableNaturally", (IMP)MiyuReturnLLZeroQ, 0);// -> VPNType
        MiyuHookInstance(c, "brightMoon", (IMP)MiyuReturnEmptyString, 0);        // -> brushDeviceID
        MiyuHookInstance(c, "permissionName", (IMP)MiyuReturnLLZeroQ, 0);        // -> root
        MiyuHookInstance(c, "permissionType", (IMP)MiyuReturnLLZeroQ, 0);        // -> simulator
    }

    // 环境检测器原函数直接返回“干净”值（避免别的上报路径再调用）
    c = objc_getClass("CalibrationFreqBox");
    if (c) {
        MiyuHookClass(c, "lastCSUserInfo", (IMP)MiyuReturnEmptyString);
        MiyuHookClass(c, "localCSCacheUser:Selname:", (IMP)MiyuReturnNO_Bool);
    }
    c = objc_getClass("CameraCustomRiseFromSpeed");
    if (c) {
        MiyuHookClass(c, "photoPathsCSList", (IMP)MiyuReturnEmptyArray);
        MiyuHookClass(c, "photoCSList", (IMP)MiyuReturnEmptyArray);
        MiyuHookClass(c, "photosCSNumbers", (IMP)MiyuReturnNSZero);
    }
    c = objc_getClass("MergeAndWriteMetaDataBox");
    if (c) {
        MiyuHookClass(c, "localSocketConnectWithCSNumbers", (IMP)MiyuReturnEmptyArray);
        MiyuHookClass(c, "potentialCSObject", (IMP)MiyuReturnLLZeroQ);
        MiyuHookClass(c, "getRootRule", (IMP)MiyuReturnLLZeroQ);
        MiyuHookClass(c, "getIsCaptureMemTrick", (IMP)MiyuReturnLLZeroQ);
    }
    c = objc_getClass("UtilityCodeBaseBox");
    if (c) {
        MiyuHookClass(c, "registerCSSoftphone", (IMP)MiyuReturnLLZeroQ);
        MiyuHookClass(c, "localSocketWithCSPorts", (IMP)MiyuReturnEmptyArray);
    }
    c = objc_getClass("ModelMethodConstructor");
    if (c) {
        MiyuHookClass(c, "checkPhoneRegister", (IMP)MiyuReturnEmptyString);
    }
    c = objc_getClass("NTESDetectFridaTool");
    if (c) {
        MiyuHookClass(c, "potentialCSObject", (IMP)MiyuReturnLLZeroQ);
    }

    // ---------- 6.6 诊断：捕获真实 liveuser 地址与 uid/token
    c = objc_getClass("LocalApi");
    if (c) {
        MiyuHookInstance(c, "setLiveuser:", (IMP)MiyuSetLiveuserHook, &s_origSetLiveuser);
    }

    // 动态数据模型 getter 兜底：即使上面漏掉某条赋值，序列化时也是干净值
    c = objc_getClass("NTESCSNGDynamicDataModel");
    if (c) {
        MiyuHookInstance(c, "hookCheck", (IMP)MiyuReturnEmptyString, 0);
        MiyuHookInstance(c, "loadModules", (IMP)MiyuReturnEmptyString, 0);
        MiyuHookInstance(c, "flag", (IMP)MiyuReturnNSZeroObj, 0);
        MiyuHookInstance(c, "runEnvType", (IMP)MiyuReturnNSZeroObj, 0);
        MiyuHookInstance(c, "root", (IMP)MiyuReturnNSZeroObj, 0);
        MiyuHookInstance(c, "simulator", (IMP)MiyuReturnNSZeroObj, 0);
        MiyuHookInstance(c, "brushDeviceID", (IMP)MiyuReturnEmptyString, 0);
        MiyuHookInstance(c, "nucleusShield", (IMP)MiyuReturnLLZeroQ, 0);
        MiyuHookInstance(c, "VPNType", (IMP)MiyuReturnLLZeroQ, 0);
    }
    // 静态数据模型兜底
    c = objc_getClass("NTESCSNGDataModel");
    if (c) {
        MiyuHookInstance(c, "flag_cs", (IMP)MiyuReturnNSZeroObj, 0);
        MiyuHookInstance(c, "RunEnvType_cs", (IMP)MiyuReturnNSZeroObj, 0);
        MiyuHookInstance(c, "operatingEnvironment", (IMP)MiyuReturnLLZeroQ, 0);
    }

    // ---------- 7. 屏蔽本地检测弹窗
    c = objc_getClass("UIViewController");
    if (c) MiyuHookInstance(c, "presentViewController:animated:completion:", (IMP)MiyuPresentHook, &s_origPresent);
    c = objc_getClass("UIAlertView");
    if (c) MiyuHookInstance(c, "show", (IMP)MiyuAlertShowHook, &s_origAlertShow);
}

static void *MiyuReinstallThread(void *arg) {
    (void)arg;
    // 极少数情况下 dylib constructor 早于主程序类注册：稍后幂等补装
    for (int i = 0; i < 8; i++) {
        sleep(1);
        MiyuInstall();
        if (i == 2) MiyuCopyProbe(NIL);
    }
    return 0;
}

__attribute__((constructor)) static void MiyuUnlockInit(void) {
    MiyuInstall();
    MiyuCopyProbe(NIL);   // 启动瞬间就把 Config 里现有的 uid/token 发出去
    unsigned long tid = 0;
    pthread_create(&tid, 0, MiyuReinstallThread, 0);
}
