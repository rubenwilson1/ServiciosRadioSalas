package com.serviciosderadio.talk

/**
 * El nucleo del cliente, que es el mismo C++ de la aplicacion de Windows.
 * Aqui solo se declaran las llamadas; el trabajo lo hace cliente-jni.cpp.
 */
object Nucleo {
    init {
        System.loadLibrary("talk")
    }

    external fun nuevo(): Long
    external fun conectar(maneja: Long, host: String, puerto: Int): Boolean
    external fun entrar(maneja: Long, usuario: String, clave: String): Boolean
    external fun administrador(maneja: Long): Boolean
    external fun listar(maneja: Long): Array<String>
    external fun crear(maneja: Long, sala: String, publica: Boolean): Boolean
    external fun unirse(maneja: Long, sala: String): Boolean
    external fun codec(maneja: Long): String
    external fun chat(maneja: Long, texto: String): Boolean
    external fun atender(maneja: Long): Array<String>
    external fun enviarAudio(maneja: Long, datos: ShortArray, cuantas: Int): Boolean
    external fun sacarAudio(maneja: Long, destino: ShortArray): Int
    external fun cerrar(maneja: Long)
    external fun liberar(maneja: Long)
}
