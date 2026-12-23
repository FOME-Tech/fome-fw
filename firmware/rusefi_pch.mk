# Every build has its own copy of the precompiled header, in its own build directory: they're built by different
# compilers with different defines, so one build can't use another's (and with -Werror, fails if it finds it).
PCHBUILDDIR = $(BUILDDIR)/pch
PCHOBJ = $(addprefix $(PCHBUILDDIR)/, $(notdir $(PCHSRC:.h=.h.gch)))

# Add the PCH dir to source path
SRCPATHS += $(PCH_DIR)

# GCC looks for pch.h.gch, then pch.h, in one include directory after another. The first match wins, so this must
# be ahead of PCH_DIR. Having found one there, it won't go on to PCH_DIR if it can't use it, which is the case when a
# file includes pch.h twice, so there has to be a pch.h next to it.
#
# This starts again from the original list because ChibiOS 21.11's rules.mk sorts IINCDIR, and the order matters.
IINCDIR := -I$(PCHBUILDDIR) $(patsubst %,-I%,$(INCDIR) $(DINCDIR) $(UINCDIR))

# Compile precompiled header file(s) as a cpp file, but output to .h.gch file
$(PCHOBJ) : $(PCHBUILDDIR)/%.h.gch : %.h Makefile
	@mkdir -p $(@D)
	@echo '#include "$<"' > $(@:.gch=)
ifeq ($(USE_VERBOSE_COMPILE),yes)
	@echo
	$(CPPC) -c $(CPPFLAGS) $(AOPT) -I. $(IINCDIR) $< -o $@
else
	@echo Compiling $(<F)
	@$(CPPC) -c $(CPPFLAGS) $(AOPT) -I. $(IINCDIR) $< -o $@
endif

# Make all cpp objects explicitly depend on the PCH
# TCPPOBJS is from ChibiOS 20.3's rules.mk, and CPPOBJS from 21.11's
$(TCPPOBJS) $(CPPOBJS) : $(PCHOBJ)
$(ACPPOBJS) : $(PCHOBJ)
