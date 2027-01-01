CXX ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra
LIBS ?= -l:libmp3lame.so.0
# El https de la web necesita OpenSSL. Con TLS=0 el servidor se compila sin el
# (solo http), que es lo que hace falta en un equipo sin las cabeceras.
TLS ?= 0
ifeq ($(TLS),1)
LIBS += -lssl -lcrypto
CXXFLAGS += -DSRSALAS_TLS
endif

todo: srsalas-enlaces srsalas-servidor pruebas/cliente-falso pruebas/control pruebas/prueba-nucleo pruebas/prueba-audio

srsalas-enlaces: src/srsalas-enlaces.cpp src/comun.h
	$(CXX) $(CXXFLAGS) -o $@ src/srsalas-enlaces.cpp

srsalas-servidor: src/servidor.cpp src/comun.h
	$(CXX) $(CXXFLAGS) -o $@ src/servidor.cpp $(LIBS)

pruebas/cliente-falso: pruebas/cliente-falso.cpp src/comun.h src/mp3.h
	$(CXX) $(CXXFLAGS) -o $@ pruebas/cliente-falso.cpp $(LIBS)

pruebas/hmac-vector: pruebas/hmac-vector.cpp src/comun.h
	$(CXX) $(CXXFLAGS) -o $@ pruebas/hmac-vector.cpp

pruebas/prueba-nucleo: pruebas/prueba-nucleo.cpp cliente/nucleo.h src/comun.h
	$(CXX) $(CXXFLAGS) -o $@ pruebas/prueba-nucleo.cpp $(LIBS)

pruebas/prueba-audio: pruebas/prueba-audio.cpp cliente/formato-audio.h cliente/cola-audio.h src/comun.h
	$(CXX) $(CXXFLAGS) -o $@ pruebas/prueba-audio.cpp

pruebas/control: pruebas/control.cpp src/comun.h
	$(CXX) $(CXXFLAGS) -o $@ pruebas/control.cpp

pruebas/codec-prueba: pruebas/codec-prueba.cpp
	$(CXX) $(CXXFLAGS) -o $@ pruebas/codec-prueba.cpp $(LIBS) -lm

pruebas: todo pruebas/hmac-vector
	bash pruebas/pruebas.sh
	bash pruebas/pruebas-servidor.sh
	bash pruebas/pruebas-archivos.sh
	bash pruebas/pruebas-nucleo.sh
	bash pruebas/pruebas-audio.sh
	bash pruebas/pruebas-web.sh

limpia:
	rm -f srsalas-enlaces srsalas-servidor pruebas/cliente-falso pruebas/control pruebas/prueba-nucleo pruebas/prueba-audio pruebas/hmac-vector

.PHONY: todo pruebas limpia
