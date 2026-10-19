.DEFAULT_GOAL := all
PYTHON ?= python3
.PHONY: all doctor deps release test-host package package-release format check-format
all:
	$(PYTHON) tools/build.py build --mode debug
doctor:
	$(PYTHON) tools/build.py doctor
deps:
	$(PYTHON) tools/dependencies.py
release:
	$(PYTHON) tools/build.py build --mode release
test-host:
	$(PYTHON) tools/test_host.py
format:
	$(PYTHON) tools/format_code.py --write
check-format:
	$(PYTHON) tools/format_code.py --check
package: all test-host
	$(PYTHON) tools/package.py --mode debug
package-release: release test-host
	$(PYTHON) tools/package.py --mode release
