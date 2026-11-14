# ──────────── #
# ── COLORS ── #
# ──────────── #

NC    				= \033[0m
RED     			= \033[0;31m
GREEN   			= \033[0;32m
YELLOW  			= \033[0;33m
BLUE    			= \033[0;34m
MAGENTA 			= \033[0;35m
CYAN    			= \033[0;36m
WHITE   			= \033[0;37m
INV_RED  			= \033[7;31m
INV_GREEN	  		= \033[7;32m
INV_YELLOW  		= \033[7;33m
INV_BLUE  			= \033[7;34m
INV_MAGENTA			= \033[7;35m
INV_CYAN			= \033[7;36m
INV_WHITE			= \033[7;37m
BG_CYAN				= \033[40m
FG_YELLOW			= \033[89m
COUNTER 			= 0

# ────────── #
# ── NAME ── #
# ────────── #

NAME		= taskmaster

# ─────────── #
# ── FLAGS ── #
# ─────────── #

CC			= clang++
CFLAGS		= -Wall -Wextra -Werror -std=c++17 -g
CEFLAGS		= -lm -lcrypt

# ───────────────── #
# ── DIRECTORIES ── #
# ───────────────── #

INC_DIR		= inc/
BLD_DIR		= build/
OBJ_DIR		= $(BLD_DIR)obj/
SRC_DIR		= src/
SHARED_DIR	= ../Shared/
SHARED_INC	= $(SHARED_DIR)inc/
SHARED_SRC	= $(SHARED_DIR)src/

# ─────────── #
# ── FILES ── #
# ─────────── #

SRCS		= Config/Options.cpp Config/Initialize.cpp			\
			  Config/Load.cpp Config/Include.cpp				\
			  Config/Section.cpp Config/Keys.cpp				\
																\
			  Logging/TaskmasterLog.cpp Logging/LogRotate.cpp	\
			  Logging/ProcessOutput.cpp							\
																\
			  Taskmaster/Main.cpp Taskmaster/Taskmaster.cpp		\
			  Taskmaster/Pidlock.cpp Taskmaster/Control.cpp		\
																\
			  Programs/Program.cpp Programs/Process.cpp			\
			  Programs/Group.cpp Programs/Spawn.cpp				\
																\
			  Servers/UnixServer.cpp Servers/InetServer.cpp		\
			  Servers/HttpServer.cpp Servers/Api.cpp			\
																\
			  Loop/Signal.cpp Loop/Epoll.cpp Loop/Event.cpp		\
																\
			  Utils/String.cpp Utils/Environment.cpp			\
			  Utils/Path.cpp Utils/Globbing.cpp					\
			  Utils/Parser.cpp Utils/Validators.cpp				\
			  Utils/Error.cpp Utils/Array.cpp

SHARED_SRCS	= Json.cpp Crypto.cpp Http.cpp WebSocket.cpp

WEB_SRC		= web/index.html
WEB_CPP		= $(BLD_DIR)gen/Web.cpp
WEB_OBJ		= $(OBJ_DIR)gen/Web.o

# ───────────────────────────────────────────────────────────── #
# ─────────────────────────── RULES ─────────────────────────── #
# ───────────────────────────────────────────────────────────── #

all: _show_title
$(NAME): _show_title

SRC_PATHS	= $(addprefix $(SRC_DIR), $(SRCS)) $(addprefix $(SHARED_SRC), $(SHARED_SRCS)) $(WEB_SRC)
OBJS		= $(SRCS:%.cpp=$(OBJ_DIR)%.o) $(SHARED_SRCS:%.cpp=$(OBJ_DIR)Shared/%.o) $(WEB_OBJ)
DEPS		= $(OBJS:.o=.d)
-include $(DEPS)

_compile: $(OBJS)
	@$(MAKE) -s _hide_cursor
#	Create folder
	@mkdir -p $(BLD_DIR)

#	Compile
	@printf "\r%50s\r\t$(CYAN)Compiling... $(YELLOW)$(NAME)d$(NC)"
	@$(CC) $(CFLAGS) -o $(NAME)d $(OBJS) $(CEFLAGS)
	@printf "\r%50s\r\t$(CYAN)Compiled    $(GREEN)✓ $(YELLOW)$(NAME)d$(NC)\n"

	@$(MAKE) -s _progress; printf "\n"
	@$(MAKE) -s _show_cursor

# ───────────── #
# ── OBJECTS ── #
# ───────────── #

-include $(DEPS)

$(OBJ_DIR)%.o: $(SRC_DIR)%.cpp
	@$(MAKE) -s _hide_cursor
#	Create folder
	@mkdir -p $(@D)

#	Compile objects
	@filename=$$(basename $<); filename=$${filename%.*}; \
	BAR=$$(printf "/ — \\ |" | cut -d" " -f$$(($(COUNTER) % 4 + 1))); \
	printf "\r%50s\r\t$(CYAN)Compiling... $(GREEN)$$BAR $(YELLOW)$$filename$(NC)"; \
	$(eval COUNTER=$(shell echo $$(($(COUNTER)+1))))
	@$(CC) $(CFLAGS) -I$(INC_DIR) -I$(SHARED_INC) -MMD -o $@ -c $<

$(OBJ_DIR)Shared/%.o: $(SHARED_SRC)%.cpp
	@$(MAKE) -s _hide_cursor
#	Create folder
	@mkdir -p $(@D)

#	Compile objects
	@filename=$$(basename $<); filename=$${filename%.*}; \
	BAR=$$(printf "/ — \\ |" | cut -d" " -f$$(($(COUNTER) % 4 + 1))); \
	printf "\r%50s\r\t$(CYAN)Compiling... $(GREEN)$$BAR $(YELLOW)$$filename$(NC)"; \
	$(eval COUNTER=$(shell echo $$(($(COUNTER)+1))))
	@$(CC) $(CFLAGS) -I$(INC_DIR) -I$(SHARED_INC) -MMD -o $@ -c $<

# The web page goes inside the binary as a raw string
$(WEB_CPP): $(WEB_SRC)
	@mkdir -p $(@D)
	@if grep -q ')TMWEB"' $<; then printf "\n\t$(RED)$< cannot contain )TMWEB\"$(NC)\n"; exit 1; fi
	@{ printf '#include "Servers/Web.hpp"\n\nconst char Web::index_html[] = R"TMWEB('; cat $<; printf ')TMWEB";\nconst size_t Web::index_size = sizeof(Web::index_html) - 1;\n'; } > $@

$(WEB_OBJ): $(WEB_CPP)
	@mkdir -p $(@D)
	@printf "\r%50s\r\t$(CYAN)Compiling... $(GREEN)/ $(YELLOW)web$(NC)"
	@$(CC) $(CFLAGS) -I$(INC_DIR) -o $@ -c $<

# ───────────────── #
# ── EXTRA RULES ── #
# ───────────────── #

_show_title:
	@$(MAKE) -s _hide_cursor
	@$(MAKE) -s _title

#	Check if source exists and needs recompiling
	@if  [ ! -n "$(NAME)d" ] || [ ! -n "$(SRCS)" ] || [ ! -d "$(SRC_DIR)" ]; then \
        printf "\t$(CYAN)Source files don't exist$(NC)"; \
		printf "\n\t$(WHITE)──────────────────────────$(NC)"; \
		$(MAKE) -s _progress; printf "\n" \
		$(MAKE) -s _show_cursor; \
	elif [ -f "$(NAME)d" ] && \
		[ -z "$$(find $(SRC_PATHS) -newer "$(NAME)d" 2>/dev/null; find inc $(SHARED_INC) -name '*.hpp' -newer "$(NAME)d" 2>/dev/null)" ] && \
		[ $$(find $(OBJS) 2>/dev/null | wc -l) -eq $$(echo "$(OBJS)" | wc -w) ]; then \
        printf "\t$(GREEN)✓ $(YELLOW)$(NAME)d$(CYAN) is up to date$(NC)"; \
		printf "\n\t$(WHITE)──────────────────────────$(NC)"; \
		$(MAKE) -s _progress; printf "\n" \
		$(MAKE) -s _show_cursor; \
	else \
		printf "\n\t$(WHITE)──────────────────────────$(NC)\033[1A\r"; \
		$(MAKE) -s _compile; \
	fi
	@$(MAKE) -s _show_cursor

# ───────────────────────────────────────────────────────────── #
# ───────────────────────── RE - CLEAN ─────────────────────────#
# ───────────────────────────────────────────────────────────── #

# ───────────── #
# ── RE-MAKE ── #
# ───────────── #

re:
	@$(MAKE) -s _hide_cursor
	@$(MAKE) -s _title

#	Check if source exists and needs recompiling
	@if  [ ! -n "$(NAME)d" ] || [ ! -n "$(SRCS)" ] || [ ! -d "$(SRC_DIR)" ]; then \
        printf "\t$(CYAN)Source files don't exist$(NC)"; \
		printf "\n\t$(WHITE)──────────────────────────$(NC)"; \
		$(MAKE) -s _progress; \
		$(MAKE) -s _show_cursor; \
	fi

#	Delete objects
	@$(MAKE) -s _delete_objects
	@if [ -f $(NAME)d ]; then \
		printf "\t$(CYAN)Deleting... $(YELLOW)$(NAME)d$(NC)"; \
		rm -f $(NAME)d; \
	fi
	@printf "\r%50s\r\t$(CYAN)Deleted     $(GREEN)✓ $(YELLOW)$(NAME)d$(NC)\n"
	@$(MAKE) -s _progress; printf "\n"
	@-find $(BLD_DIR) -type d -empty -delete >/dev/null 2>&1 || true
	@printf "\t$(WHITE)──────────────────────────\n$(NC)"
	@printf "\033[1A\033[1A\r"

#	Compile
	@$(MAKE) -s _compile

# ─────────── #
# ── CLEAN ── #
# ─────────── #

clean:
	@$(MAKE) -s _hide_cursor
	@$(MAKE) -s _title

	@$(MAKE) -s _delete_objects
	@printf "\r%50s\r\t$(CYAN)Deleted     $(GREEN)✓ $(YELLOW)objects$(NC)\n"

	@$(MAKE) -s _progress; printf "\n"
	@$(MAKE) -s _show_cursor

# ──────────── #
# ── FCLEAN ── #
# ──────────── #

fclean:
	@$(MAKE) -s _hide_cursor
	@$(MAKE) -s _title

	@$(MAKE) -s _delete_objects
	@if [ -f $(NAME)d ]; then \
		printf "\t$(CYAN)Deleting... $(YELLOW)$(NAME)d$(NC)"; \
		rm -f $(NAME)d; \
	fi
	@printf "\r%50s\r\t$(CYAN)Deleted     $(GREEN)✓ $(YELLOW)$(NAME)d$(NC)\n"
	@find $(BLD_DIR) -type d -empty -delete >/dev/null 2>&1 || true
	@find  -type d -empty -delete >/dev/null 2>&1 || true

	@$(MAKE) -s _progress; printf "\n"
	@$(MAKE) -s _show_cursor

# ───────────────────────────────────────────────────────────── #
# ───────────────────────── FUNCTIONS ───────────────────────── #
# ───────────────────────────────────────────────────────────── #

# ─────────── #
# ── TITLE ── #
# ─────────── #

_title:
	@printf "\n$(NC)\t$(INV_CYAN) $(BG_CYAN)$(FG_YELLOW)★$(INV_CYAN) $(BG_CYAN)$(FG_YELLOW)★$(INV_CYAN) $(BG_CYAN)$(FG_YELLOW)★\
	$(INV_CYAN)  $(NC)$(INV_CYAN)$(shell echo $(NAME) | tr a-z A-Z | tr '_' ' ')$(INV_CYAN)  \
	$(BG_CYAN)$(FG_YELLOW)★$(INV_CYAN) $(BG_CYAN)$(FG_YELLOW)★$(INV_CYAN) $(BG_CYAN)$(FG_YELLOW)★$(INV_CYAN) $(NC)\n"
	@printf "\t$(WHITE)──────────────────────────\n$(NC)"

# ───────────── #
# ── CURSORS ── #
# ───────────── #

_hide_cursor:
	@printf "\e[?25l"

_show_cursor:
	@printf "\e[?25h"

# ──────────────────── #
# ── DELETE OBJECTS ── #
# ──────────────────── #

_delete_objects:
	@printf "\n\t$(WHITE)──────────────────────────$(NC)\033[1A\r"
	@if [ -n "$(shell find $(OBJ_DIR) -type f -name '*.o' 2>/dev/null)" ]; then \
		COUNTER=0; \
		find $(OBJ_DIR) -type f -name '*.o' | while read -r file; do \
			BAR=$$(printf "/ — \\ |" | cut -d" " -f$$((COUNTER % 4 + 1))); \
			filename=$$(basename $$file); \
			srcpath=$$(find $(SRC_DIR) $(SHARED_SRC) -type f -name "$${filename%.o}.*" 2>/dev/null); \
			if [ -n "$$srcpath" ]; then \
				rm -f $$file $$(dirname $$file)/$${filename%.o}.d; \
				filename=$${filename%.*}; \
				printf "\r%50s\r\t$(CYAN)Deleting... $(GREEN)$$BAR $(YELLOW)$$filename$(NC)"; sleep 0.05; \
				COUNTER=$$((COUNTER+1)); \
			fi; \
		done; \
	fi; printf "\r%50s\r"
	@rm -rf $(BLD_DIR)gen $(OBJ_DIR)gen
	@-find $(BLD_DIR) -type d -empty -delete >/dev/null 2>&1 || true

wipe:
	@rm -rf $(BLD_DIR)
	@rm -rf $(NAME)d

# ─────────────────── #
# ── PROGRESS LINE ── #
# ─────────────────── #

_progress:
	@total=26; printf "\r\t"; for i in $$(seq 1 $$total); do printf "$(RED)─"; sleep 0.01; done; printf "$(NC)"
	@total=26; printf "\r\t"; for i in $$(seq 1 $$total); do printf "─"; sleep 0.01; done; printf "\n$(NC)"

# ─────────── #
# ── PHONY ── #
# ─────────── #

.PHONY: all clean fclean re wipe _show_title _title _hide_cursor _show_cursor _delete_objects _progress
