#include <sys/socket.h>
#include <netinet/in.h>   // sockaddr_in, htons, INADDR_ANY
#include <unistd.h>       // read/write/close
#include <string.h>       // memset
#include <stdio.h>        // perror

int main() {
	int fd_skt, fd_client;
	struct sockaddr_in sa;
	char buf[100];

	memset(&sa, 0, sizeof(sa));
	sa.sin_family = AF_INET;
	sa.sin_port = htons(9000);
	sa.sin_addr.s_addr = htonl(INADDR_ANY);
	

	fd_skt = socket(AF_INET, SOCK_STREAM, 0);
	bind(fd_skt, (struct sockaddr *)&sa, sizeof(sa));
	listen(fd_skt, SOMAXCONN);
	fd_client = accept(fd_skt, NULL, 0);

	ssize_t n;
	while ((n = read(fd_client, buf, sizeof(buf))) > 0) {
		write(fd_client, buf, n);
	}

	close(fd_client);
	close(fd_skt);


	return 0;
}
