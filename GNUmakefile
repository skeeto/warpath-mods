winmm.dll: src/warpath_mod.c src/forwarders.c src/winmm.def
	gcc -shared -Oz -s -D_WIN32_WINNT=0x0600 -D_WIN32_IE=0x0600 \
	  -o $@ $^ -lcomctl32 -lgdi32

clean:
	rm -f winmm.dll
