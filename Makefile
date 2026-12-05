CXX      = g++
WINDRES  = windres

ifneq ($(wildcard $(AIMP_SDK)/Sources/Cpp/apiPlugin.h),)
    SDK_CPP = $(AIMP_SDK)/Sources/Cpp
else ifneq ($(wildcard SDK/Sources/Cpp/apiPlugin.h),)
    SDK_CPP = SDK/Sources/Cpp
else
    SDK_CPP = ../SDK/Sources/Cpp
endif

CXXFLAGS = -O2 -std=c++20 -shared -static -D_UNICODE -DUNICODE -finput-charset=UTF-8 -fexec-charset=UTF-8 -I"$(SDK_CPP)"
LDFLAGS  = -lole32 -luuid -lcomctl32 -loleaut32 -lgdi32 -lgdiplus -luser32 -lcomdlg32 -lshell32 -lwinhttp -static
TARGET   = PlayCountPlugin.dll
OBJS     = PlayCountPlugin.o PlayCountDatabase.o PlayCountDialog.o PlayCountOptionsFrame.o HeatmapRenderer.o LierTagsClient.o PlayCountPlugin_res.o

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(OBJS) PlayCountPlugin.def
	$(CXX) $(CXXFLAGS) -o $@ $(OBJS) -Wl,PlayCountPlugin.def $(LDFLAGS)
	@echo "=== Build complete: $(TARGET) ==="

PlayCountPlugin.o: PlayCountPlugin.cpp PlayCountPlugin.h PlayCountDatabase.h PlayCountDialog.h PlayCountOptionsFrame.h PlayCountSettings.h
	$(CXX) $(CXXFLAGS) -c -o $@ $<

PlayCountDatabase.o: PlayCountDatabase.cpp PlayCountDatabase.h
	$(CXX) $(CXXFLAGS) -c -o $@ $<

PlayCountDialog.o: PlayCountDialog.cpp PlayCountDialog.h PlayCountPlugin.h PlayCountDatabase.h PlayCountSettings.h HeatmapRenderer.h PlayCountTheme.h LierTagsClient.h
	$(CXX) $(CXXFLAGS) -c -o $@ $<

LierTagsClient.o: LierTagsClient.cpp LierTagsClient.h
	$(CXX) $(CXXFLAGS) -c -o $@ $<

HeatmapRenderer.o: HeatmapRenderer.cpp HeatmapRenderer.h
	$(CXX) $(CXXFLAGS) -c -o $@ $<

PlayCountOptionsFrame.o: PlayCountOptionsFrame.cpp PlayCountOptionsFrame.h PlayCountPlugin.h PlayCountSettings.h
	$(CXX) $(CXXFLAGS) -c -o $@ $<

PlayCountPlugin_res.o: PlayCountPlugin.rc
	$(WINDRES) -i $< -o $@

clean:
	del /Q $(OBJS) $(TARGET) 2>nul
