all:taskmasterd taskmasterctl

taskmasterd: daemon
server: daemon
daemon:
	@mkdir -p bin
	@$(MAKE) -s -C Taskmasterd all
	@-rm -f bin/taskmasterd
	@cp Taskmasterd/taskmasterd bin/

taskmasterctl: client
client:
	@mkdir -p bin
	@$(MAKE) -s -C Taskmasterctl all
	@-rm -f bin/taskmasterctl
	@cp Taskmasterctl/taskmasterctl bin/

re:
	@$(MAKE) -s -C Taskmasterd re
	@$(MAKE) -s -C Taskmasterctl re

clean:
	@$(MAKE) -s -C Taskmasterd clean
	@$(MAKE) -s -C Taskmasterctl clean

fclean:
	@$(MAKE) -s -C Taskmasterd fclean
	@$(MAKE) -s -C Taskmasterctl fclean
	@rm -rf bin

test: all
	@python3 tests/run.py

test-valgrind: all
	@python3 tests/run.py --valgrind

wipe:
	@$(MAKE) -s -C Taskmasterd wipe
	@$(MAKE) -s -C Taskmasterctl wipe
	@rm -rf bin

.PHONY: all taskmasterd daemon server taskmasterctl client clean fclean wipe re test test-valgrind
