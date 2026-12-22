# Tests on the PC, nothing touches the board (README.md, "Tests"):
#   make -C tests

all:
	$(MAKE) -C .. pru
	cd ../pc_app && cargo build --release && cargo test --release -q
	{ seq 0 13 | sed 's/.*/test_whole_test_pattern[&]/'; echo 'not whole'; } | \
	  xargs -d '\n' -P 15 -I{} python3 -m pytest -q -p no:cacheprovider . -k {}

.PHONY: all
