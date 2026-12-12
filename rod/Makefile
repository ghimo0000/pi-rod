# rod: one C file, no dependencies. scripts/rod rebuilds it when rod.c changes.
# ask is a link to rod: a lane runs it as "$ASK" to send a help request.

all: rod ask

rod: rod.c
	$(CC) -O2 -Wall -Wextra -o rod rod.c

ask:
	ln -sf rod ask
