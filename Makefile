build_dir ?= ./build
src_dir   ?= ./src
bin_dir   ?= ./bin
vendor_dir = ./vendor

cxx_compiler ?= clang++
c_compiler   ?= clang

compiler_name = bon
target = $(bin_dir)/$(compiler_name)

includes = -Isrc -I$(vendor_dir)/mini.c/include
flags = -ggdb $(includes) -std=c++26 -Wall -Werror -Wextra -Wno-missing-field-initializers
libs = -L$(vendor_dir)/mini.c/build -lmini.c -lmini.cc -lasan

source_files = $(shell find $(src_dir) -type f -name '*.cpp')
object_files = $(patsubst $(src_dir)/%.cpp, $(build_dir)/%.o, $(source_files))
dep_files = $(patsubst $(src_dir)/%.cpp, $(build_dir)/deps/%.d, $(source_files))


all: $(target)

mini.c:
	cmake -B $(vendor_dir)/mini.c/build -S  $(vendor_dir)/mini.c/
	cmake --build $(vendor_dir)/mini.c/build

$(target): $(object_files)
	@echo "$(cxx_compiler) ...linking"
	@$(cxx_compiler) $(object_files) -o $@ $(libs)

-include $(dep_files)

$(build_dir)/%.o: $(src_dir)/%.cpp
	@mkdir -p $(dir $@)
	@mkdir -p $(build_dir)/deps
	@echo "$(cxx_compiler) $(notdir $(basename $@))"
	@$(cxx_compiler) -c $< -o $@ $(flags) -MMD -MF $(build_dir)/deps/$(notdir $(basename $@)).d
