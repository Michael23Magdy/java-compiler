CXX = g++
CXXFLAGS = -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter -pedantic -Iinclude
BIN_DIR = bin
BUILD_DIR = build

CORE_SRCS = src/input/RulesReader.cpp \
            src/input/RulesParser.cpp \
            src/regex/RegexParser.cpp \
            src/regex/RegexUtils.cpp \
            src/automata/NFA.cpp \
            src/automata/NFAConstructor.cpp \
            src/automata/NFAMerger.cpp \
            src/automata/DFA.cpp \
            src/automata/DFABuilder.cpp \
            src/automata/DFAMinimizer.cpp \
            src/generator/TransitionTable.cpp \
            src/generator/TableExporter.cpp \
            src/lexer/Lexer.cpp \
            src/lexer/SymbolTable.cpp \
            src/lexer/ErrorHandler.cpp

MAIN_SRC = src/main.cpp
MAIN_BIN = $(BIN_DIR)/lexical_analyzer_generator
PHASE2_SRCS = tests/phase2/run_parser.cpp $(wildcard src/parser/*.cpp) $(CORE_SRCS)
PHASE2_BIN = $(BIN_DIR)/run_parser

TEST_SRCS = tests/regex_tests.cpp tests/nfa_tests.cpp tests/dfa_tests.cpp tests/lexer_tests.cpp
TEST_BINS = $(BIN_DIR)/regex_tests $(BIN_DIR)/nfa_tests $(BIN_DIR)/dfa_tests $(BIN_DIR)/lexer_tests

.PHONY: all clean run run_phase2 phase2_tool phase2_tests tests test_regex test_nfa test_dfa test_lexer lab_tests lab_test

all: $(MAIN_BIN) tests

$(BIN_DIR):
	mkdir -p $(BIN_DIR)

$(MAIN_BIN): $(CORE_SRCS) $(MAIN_SRC) | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) $(CORE_SRCS) $(MAIN_SRC) -o $@

tests: $(TEST_BINS)

$(BIN_DIR)/regex_tests: tests/regex_tests.cpp $(CORE_SRCS) | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) tests/regex_tests.cpp $(CORE_SRCS) -o $@

$(BIN_DIR)/nfa_tests: tests/nfa_tests.cpp $(CORE_SRCS) | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) tests/nfa_tests.cpp $(CORE_SRCS) -o $@

$(BIN_DIR)/dfa_tests: tests/dfa_tests.cpp $(CORE_SRCS) | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) tests/dfa_tests.cpp $(CORE_SRCS) -o $@

$(BIN_DIR)/lexer_tests: tests/lexer_tests.cpp $(CORE_SRCS) | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) tests/lexer_tests.cpp $(CORE_SRCS) -o $@

run: $(MAIN_BIN)
	./$(MAIN_BIN) input/lexical_rules.txt input/test_program.java output/transition_table.txt output/tokens.txt

$(PHASE2_BIN): $(PHASE2_SRCS) $(wildcard include/*/*.h) | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) $(PHASE2_SRCS) -o $@

# Per-stage Phase 2 tool used by ../run_phase2.sh
PHASE2_TOOL_SRCS = tests/phase2/phase2.cpp $(wildcard src/parser/*.cpp) $(CORE_SRCS)
PHASE2_TOOL = $(BIN_DIR)/phase2

$(PHASE2_TOOL): $(PHASE2_TOOL_SRCS) $(wildcard include/*/*.h) | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) $(PHASE2_TOOL_SRCS) -o $@

phase2_tool: $(PHASE2_TOOL)

# ---- Phase 2 tests: make phase2_tests ----
# The library is compiled to object files once, so the five test programs link quickly.
PHASE2_LIB_OBJS = $(patsubst %.cpp,$(BUILD_DIR)/%.o,$(wildcard src/parser/*.cpp) $(CORE_SRCS))
PHASE2_UNIT_BINS = $(BIN_DIR)/p2_first_follow_tests $(BIN_DIR)/p2_parsing_table_tests \
                   $(BIN_DIR)/p2_parser_tests $(BIN_DIR)/p2_grammar_transform_tests
PHASE2_SUITE_BIN = $(BIN_DIR)/phase2_suite_tests
.SECONDARY: $(PHASE2_LIB_OBJS) $(patsubst $(BIN_DIR)/p2_%,$(BUILD_DIR)/tests/%.o,$(PHASE2_UNIT_BINS))

$(BUILD_DIR)/%.o: %.cpp $(wildcard include/*/*.h)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BIN_DIR)/p2_%: $(BUILD_DIR)/tests/%.o $(PHASE2_LIB_OBJS) | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) $^ -o $@

$(PHASE2_SUITE_BIN): $(BUILD_DIR)/tests/phase2_suite/phase2_suite_tests.o $(PHASE2_LIB_OBJS) | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) $^ -o $@

# Runs every Phase 2 test and stops at the first failing group.
phase2_tests: $(PHASE2_UNIT_BINS) $(PHASE2_SUITE_BIN) $(PHASE2_TOOL)
	@for t in $(PHASE2_UNIT_BINS); do \
	    echo "== $$t"; timeout 300 ./$$t > $(BIN_DIR)/last_test_output.txt 2>&1 \
	        && echo "   passed" || { cat $(BIN_DIR)/last_test_output.txt; echo "   FAILED"; exit 1; }; \
	done
	@echo "== grammar reader fixtures (tests/grammar_reader/run_tests.py)"
	@python3 tests/grammar_reader/run_tests.py > $(BIN_DIR)/last_test_output.txt 2>&1 \
	    && echo "   passed" || { cat $(BIN_DIR)/last_test_output.txt; echo "   FAILED"; exit 1; }
	@echo "== Phase 2 suite ($(PHASE2_SUITE_BIN))"
	@timeout 600 ./$(PHASE2_SUITE_BIN)
	@echo "== run_phase2.sh (tests/phase2_suite/run_cli_tests.py)"
	@python3 tests/phase2_suite/run_cli_tests.py

# A rejected input (exit 1) is a completed run. Build and setup failures still fail Make.
run_phase2: $(PHASE2_BIN)
	@./$(PHASE2_BIN) || test $$? -eq 1

test_regex: $(BIN_DIR)/regex_tests
	./$(BIN_DIR)/regex_tests

test_nfa: $(BIN_DIR)/nfa_tests
	./$(BIN_DIR)/nfa_tests

test_dfa: $(BIN_DIR)/dfa_tests
	./$(BIN_DIR)/dfa_tests

test_lexer: $(BIN_DIR)/lexer_tests
	./$(BIN_DIR)/lexer_tests

# Spec-driven lab tests (see tests/lab/run_lab_tests.py)
lab_tests: $(BIN_DIR)/dump_tokens

$(BIN_DIR)/dump_tokens: tests/lab/dump_tokens.cpp $(CORE_SRCS) | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) tests/lab/dump_tokens.cpp $(CORE_SRCS) -o $@

lab_test: $(BIN_DIR)/dump_tokens $(MAIN_BIN)
	python3 tests/lab/run_lab_tests.py

clean:
	rm -rf $(BIN_DIR)
