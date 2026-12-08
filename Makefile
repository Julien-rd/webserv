NAME = webserv

CXX = c++

CXXFLAGS = -Wall -Wextra -Werror -MMD -MP -std=c++98 -pedantic -g #-fsanitize=address,undefined,bounds,float-divide-by-zero

SOURCES = main.cpp

CLASS_SOURCES = Error/Error.cpp \
				Utils/Fd.cpp \
				Poller/Poller.cpp \
				Logger/Logger.cpp \
				ServerManager/ServerManager.cpp \
				Server/Server.cpp \
				Session/SessionManager.cpp

CLASS_SOURCES += $(addprefix CGI/, \
					CGI.cpp \
					CGI_helpers.cpp \
					CGIResponse.cpp)

CLASS_SOURCES += $(addprefix Client/, \
				Client.cpp \
				HttpRequest/HttpRequest.cpp \
				HttpRequest/HttpRequestGetters.cpp \
				HttpRequest/HttpRequestHelpers.cpp\
				HttpResponse/HttpResponse.cpp \
				HttpResponse/ReasonPhrase.cpp \
				HttpResponse/Upload.cpp)

CLASS_SOURCES += $(addprefix ConfigParser/, \
				ConfigPrint.cpp \
				DirectiveHandlers.cpp \
				EvalTree.cpp \
				Lookup.cpp \
				Parser.cpp \
				ParseTree.cpp \
				Tokenizer.cpp)

ALL_SOURCES = $(SOURCES) $(CLASS_SOURCES)

OBJ_DIR = objects/
OBJS = $(ALL_SOURCES:%.cpp=$(OBJ_DIR)%.o)
DEPS = $(OBJS:.o=.d)

all: $(NAME)

$(NAME): $(OBJS)
	@$(CXX) $(CXXFLAGS) $(OBJS) -o $@

$(OBJ_DIR)%.o: %.cpp
	@mkdir -p $(dir $@)
	@$(CXX) $(CXXFLAGS) -c $< -o $@

CONFIG ?= config/default.conf

run: all
	./$(NAME) $(CONFIG)

runval: CXXFLAGS:= -Wall -Wextra -Werror -std=c++98 -pedantic -g
runval: re
	valgrind --leak-check=full --show-leak-kinds=all --track-fds=yes ./$(NAME) $(CONFIG)

runsan: CXXFLAGS:= -std=c++98 -g -fsanitize=address,leak,undefined,bounds,float-divide-by-zero
runsan: re
	./$(NAME) $(CONFIG)

clean:
	@rm -rf $(OBJ_DIR)

fclean: clean
	@rm -rf $(NAME)
	
-include $(DEPS)

re: fclean all

.PHONY: all clean fclean re run runval runsan

