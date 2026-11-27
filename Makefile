PYTHON ?= python
.PHONY: all test package install clean
all:
	$(PYTHON) tools/build.py build
test:
	$(PYTHON) tools/build.py test
package:
	$(PYTHON) tools/build.py package
install:
	$(PYTHON) tools/build.py install
clean:
	$(PYTHON) tools/build.py clean
