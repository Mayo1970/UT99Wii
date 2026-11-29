#include <stdarg.h>
#include <string.h>
#include <sys/select.h>
#include <sys/types.h>

// libogc ships socket() but not select/ioctl/gethostname; route them to its net_* calls.
// TODO(UTW-21): replace with the real Wii network driver.
extern "C"
{
	int net_select(int maxfdp1, fd_set* readset, fd_set* writeset, fd_set* exceptset, struct timeval* timeout);
	int net_ioctl(int s, unsigned int cmd, void* argp);

	int select(int n, fd_set* readfds, fd_set* writefds, fd_set* exceptfds, struct timeval* timeout)
	{
		return net_select(n, readfds, writefds, exceptfds, timeout);
	}

	int ioctl(int fd, int request, ...)
	{
		va_list Args;
		va_start(Args, request);
		void* Arg = va_arg(Args, void*);
		va_end(Args);
		return net_ioctl(fd, (unsigned int)request, Arg);
	}

	int gethostname(char* name, size_t len)
	{
		if (!name || len == 0)
			return -1;
		strncpy(name, "wii", len);
		name[len - 1] = 0;
		return 0;
	}
}
