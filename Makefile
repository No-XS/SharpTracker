CXX := g++
CXXFLAGS := -O2 -std=c++17 -Wall -Wno-unused-function -MMD -MP -Isrc -Isrc/resid
LDFLAGS := -lmingw32 -lSDL2main -lSDL2 -lcomdlg32 -static-libgcc -static-libstdc++ -mwindows

APP_SRCS := \
	src/main.cpp \
	src/player/st64_player.cpp \
	src/player/st64_audio.cpp \
	src/ui/st64_screen.cpp \
	src/ui/st64_filter_win.cpp \
	src/export/st64_export.cpp

RESID_SRCS := \
	src/resid/sid.cpp \
	src/resid/voice.cpp \
	src/resid/wave.cpp \
	src/resid/envelope.cpp \
	src/resid/filter.cpp \
	src/resid/extfilt.cpp \
	src/resid/pot.cpp \
	src/resid/version.cpp \
	src/resid/wave6581_PST.cpp \
	src/resid/wave6581_PS_.cpp \
	src/resid/wave6581_P_T.cpp \
	src/resid/wave6581__ST.cpp \
	src/resid/wave8580_PST.cpp \
	src/resid/wave8580_PS_.cpp \
	src/resid/wave8580_P_T.cpp \
	src/resid/wave8580__ST.cpp

APP_OBJS   := $(APP_SRCS:.cpp=.o)
RESID_OBJS := $(RESID_SRCS:.cpp=.o)
TARGET     := SharpTracker64.exe

all: $(TARGET)

$(TARGET): $(APP_OBJS) $(RESID_OBJS)
	$(CXX) -o $@ $^ $(LDFLAGS)

src/resid/%.o: src/resid/%.cpp
	$(CXX) -O2 -std=c++11 -w -DVERSION='"0.16"' -Isrc/resid -c $< -o $@

src/%.o: src/%.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

clean:
	rm -f $(APP_OBJS) $(APP_OBJS:.o=.d) $(RESID_OBJS) $(TARGET)

-include $(APP_OBJS:.o=.d)
