CXX ?= g++
CXXFLAGS ?= -O2
# make SANITIZE=1：AddressSanitizer + UndefinedBehaviorSanitizer 构建（运行时需 LD_PRELOAD 对应运行时库）
SANITIZE ?= 0
ifeq ($(SANITIZE),1)
CXXFLAGS += -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer
endif
FRAYXEL_DIR ?= ../Frayxel-Frame-Generation
FRAYXEL_INCLUDE ?= $(FRAYXEL_DIR)/native
BUILD_DIR ?= build

PREFIX ?= $(HOME)/.local
LIBDIR ?= $(PREFIX)/lib/frayxel
BINDIR ?= $(PREFIX)/bin
IMPLICIT_LAYER_DIR ?= $(PREFIX)/share/vulkan/implicit_layer.d

# 可选：安装时把指定 Frayxel 运行时库复制到安装目录（例如 ../frayxel-build/libfrayxel_vk.so）
FRAYXEL_LIB_SO ?=

COMMON = -std=c++17 -fPIC $(CXXFLAGS) -Wall -Wextra -Wno-missing-field-initializers
LAYER_CPPFLAGS = -include compat/linux_compat.h -I$(FRAYXEL_INCLUDE)
LIBDL = -ldl -pthread

.PHONY: all clean install uninstall

all: $(BUILD_DIR)/libfrayxel_layer.so $(BUILD_DIR)/libfx_vk_shim.so

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/libfrayxel_layer.so: src/frayxel_layer.cpp compat/linux_compat.h $(FRAYXEL_INCLUDE)/frayxel_rt_vk.h | $(BUILD_DIR)
	$(CXX) $(COMMON) -shared $(LAYER_CPPFLAGS) src/frayxel_layer.cpp -o $@ $(LIBDL)

$(BUILD_DIR)/libfx_vk_shim.so: src/fx_vk_shim.cpp | $(BUILD_DIR)
	$(CXX) $(COMMON) -shared src/fx_vk_shim.cpp -o $@ $(LIBDL)

install: all
	install -d $(DESTDIR)$(LIBDIR) $(DESTDIR)$(IMPLICIT_LAYER_DIR) $(DESTDIR)$(BINDIR)
	install -m 755 $(BUILD_DIR)/libfrayxel_layer.so $(DESTDIR)$(LIBDIR)/
	install -m 755 $(BUILD_DIR)/libfx_vk_shim.so $(DESTDIR)$(LIBDIR)/
	@if [ -n "$(FRAYXEL_LIB_SO)" ]; then install -m 755 "$(FRAYXEL_LIB_SO)" "$(DESTDIR)$(LIBDIR)/libfrayxel_vk.so"; fi
	install -m 755 scripts/frayxel_mh_*.sh $(DESTDIR)$(BINDIR)/
	sed 's|@LIBDIR@|$(abspath $(LIBDIR))|g' manifest/VkLayer_FRAYXEL_frame_generation.json.in \
		> $(DESTDIR)$(IMPLICIT_LAYER_DIR)/VkLayer_FRAYXEL_frame_generation.json
	@echo "Installed layer to $(DESTDIR)$(LIBDIR)"
	@echo "If libfrayxel_vk.so is not in $(LIBDIR), set FRAYXEL_LIB=/path/to/libfrayxel_vk.so"

uninstall:
	rm -f $(DESTDIR)$(IMPLICIT_LAYER_DIR)/VkLayer_FRAYXEL_frame_generation.json
	rm -f $(DESTDIR)$(LIBDIR)/libfrayxel_layer.so $(DESTDIR)$(LIBDIR)/libfx_vk_shim.so
	rm -f $(DESTDIR)$(BINDIR)/frayxel_mh_*.sh

clean:
	rm -rf $(BUILD_DIR)
