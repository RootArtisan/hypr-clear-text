CXXFLAGS ?= -O2
hypr-clear-text.so: main.cpp shader.hpp
	$(CXX) -std=c++26 -shared -fPIC -Wall $(CXXFLAGS) $$(pkg-config --cflags hyprland pixman-1 libdrm) main.cpp -o $@
# Every build gets its own file. Hyprland keeps a plugin's file mapped even after unloading it, so writing over it
# (cp does that) crashes the whole session at the next load.
DEST ?= $(HOME)/.local/share/hypr-clear-text
install: hypr-clear-text.so
	@mkdir -p $(DEST); to=$(DEST)/hypr-clear-text-$$(sha256sum $< | cut -c1-12).so; \
	[ -e $$to ] || { cp $< $$to.new && mv $$to.new $$to; }; echo $$to
clean:
	rm -f hypr-clear-text.so
.PHONY: install clean
