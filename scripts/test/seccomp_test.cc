// 网络沙箱单测：装好 seccomp 过滤器后，socket/socketpair 必须返回 EPERM，
// 而普通文件与内存操作不受影响。直接编进 seccomp_test 运行，不依赖 compile_server。
#include <cstdio>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include "../../apps/compile_server/core/sandbox.hpp"

int main()
{
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0)
    {
        printf("FAIL prctl(NO_NEW_PRIVS): %s\n", strerror(errno));
        return 1;
    }
    std::string err;
    if (!ns_sandbox::RestrictNetwork(&err))
    {
        printf("FAIL install: %s\n", err.c_str());
        return 1;
    }

    errno = 0;
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd >= 0)
    {
        printf("FAIL socket() 未被拦截\n");
        close(fd);
        return 1;
    }
    if (errno != EPERM)
    {
        printf("FAIL socket() errno=%d (%s), 期望 EPERM\n", errno, strerror(errno));
        return 1;
    }

    errno = 0;
    int sv[2] = {-1, -1};
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0)
    {
        printf("FAIL socketpair() 未被拦截\n");
        close(sv[0]);
        close(sv[1]);
        return 1;
    }
    if (errno != EPERM)
    {
        printf("FAIL socketpair() errno=%d, 期望 EPERM\n", errno);
        return 1;
    }

    // 正常文件访问不能被误伤
    const int devnull = open("/dev/null", O_RDONLY);
    if (devnull < 0)
    {
        printf("FAIL open(/dev/null): %s\n", strerror(errno));
        return 1;
    }
    close(devnull);

    printf("PASS 网络系统调用被拒绝，普通文件访问正常\n");
    return 0;
}
