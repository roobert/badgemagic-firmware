# B1144C firmware and simulator defaults. Override individually on the make command line.
ifeq ($(B1144C),1)
SPLASH ?= 0
CLOCK ?= 0
GAMES ?= 0
else
SPLASH ?= 1
CLOCK ?= 1
GAMES ?= 1
endif

$(foreach key,SPLASH CLOCK GAMES,$(if $(filter 0 1,$($(key))),,$(error $(key) must be 0 or 1)))
FEATURE_FLAGS = -DBADGE_SPLASH=$(SPLASH) -DBADGE_CLOCK=$(CLOCK) -DBADGE_GAMES=$(GAMES)
