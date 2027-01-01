// cliente-jni.cpp - puente entre la aplicación de Android y el núcleo del cliente.
//
// El núcleo es el mismo C++ que usa la aplicación de Windows (cliente/nucleo.h):
// hablar con el servidor, entrar, salas, chat y audio. Aquí solo se envuelve para
// que Kotlin lo pueda llamar.
//
// Todo se pide desde Kotlin, sin devoluciones de llamada desde hilos de C++: el
// audio que llega se guarda en un búfer y Kotlin lo recoge cuando puede.

#include <jni.h>

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "nucleo.h"

using namespace salas;

namespace {

struct Envoltorio {
    Cliente cliente;
    std::mutex candado;
    std::vector<int16_t> recibido;
};

Envoltorio *envoltorio(jlong maneja) { return reinterpret_cast<Envoltorio *>(maneja); }

std::string a_std(JNIEnv *env, jstring texto) {
    if (texto == nullptr) return std::string();
    const char *c = env->GetStringUTFChars(texto, nullptr);
    std::string salida(c == nullptr ? "" : c);
    if (c != nullptr) env->ReleaseStringUTFChars(texto, c);
    return salida;
}

jobjectArray a_array(JNIEnv *env, const std::vector<std::string> &lineas) {
    jclass clase = env->FindClass("java/lang/String");
    jobjectArray resultado = env->NewObjectArray(static_cast<jsize>(lineas.size()), clase, nullptr);
    for (size_t i = 0; i < lineas.size(); ++i)
        env->SetObjectArrayElement(resultado, static_cast<jsize>(i),
                                   env->NewStringUTF(lineas[i].c_str()));
    return resultado;
}

} // namespace

extern "C" {

JNIEXPORT jlong JNICALL Java_com_serviciosderadio_talk_Nucleo_nuevo(JNIEnv *, jobject) {
    auto *e = new Envoltorio();
    e->cliente.al_recibir_audio([e](const int16_t *muestras, size_t cuantas) {
        std::lock_guard<std::mutex> guard(e->candado);
        const size_t tope = 16000 * 2 * 2;  // 2 segundos de estéreo a 16 kHz
        if (e->recibido.size() + cuantas > tope) return;
        e->recibido.insert(e->recibido.end(), muestras, muestras + cuantas);
    });
    return reinterpret_cast<jlong>(e);
}

JNIEXPORT jboolean JNICALL Java_com_serviciosderadio_talk_Nucleo_conectar(JNIEnv *env, jobject,
                                                                          jlong maneja,
                                                                          jstring host,
                                                                          jint puerto) {
    if (envoltorio(maneja) == nullptr) return JNI_FALSE;
    return envoltorio(maneja)->cliente.conectar(a_std(env, host), puerto) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_com_serviciosderadio_talk_Nucleo_entrar(JNIEnv *env, jobject,
                                                                        jlong maneja,
                                                                        jstring usuario,
                                                                        jstring clave) {
    if (envoltorio(maneja) == nullptr) return JNI_FALSE;
    return envoltorio(maneja)->cliente.entrar(a_std(env, usuario), a_std(env, clave)) ? JNI_TRUE
                                                                                     : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_com_serviciosderadio_talk_Nucleo_administrador(JNIEnv *, jobject,
                                                                              jlong maneja) {
    if (envoltorio(maneja) == nullptr) return JNI_FALSE;
    return envoltorio(maneja)->cliente.administrador() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jobjectArray JNICALL Java_com_serviciosderadio_talk_Nucleo_listar(JNIEnv *env, jobject,
                                                                            jlong maneja) {
    if (envoltorio(maneja) == nullptr) return a_array(env, {});
    return a_array(env, envoltorio(maneja)->cliente.listar());
}

JNIEXPORT jboolean JNICALL Java_com_serviciosderadio_talk_Nucleo_crear(JNIEnv *env, jobject,
                                                                       jlong maneja, jstring sala,
                                                                       jboolean publica) {
    if (envoltorio(maneja) == nullptr) return JNI_FALSE;
    return envoltorio(maneja)->cliente.crear(a_std(env, sala), publica == JNI_TRUE) ? JNI_TRUE
                                                                                    : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_com_serviciosderadio_talk_Nucleo_unirse(JNIEnv *env, jobject,
                                                                       jlong maneja, jstring sala) {
    if (envoltorio(maneja) == nullptr) return JNI_FALSE;
    return envoltorio(maneja)->cliente.unirse(a_std(env, sala)) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jstring JNICALL Java_com_serviciosderadio_talk_Nucleo_codec(JNIEnv *env, jobject,
                                                                      jlong maneja) {
    if (envoltorio(maneja) == nullptr) return env->NewStringUTF("");
    return env->NewStringUTF(envoltorio(maneja)->cliente.codec().c_str());
}

JNIEXPORT jboolean JNICALL Java_com_serviciosderadio_talk_Nucleo_chat(JNIEnv *env, jobject,
                                                                      jlong maneja, jstring texto) {
    if (envoltorio(maneja) == nullptr) return JNI_FALSE;
    return envoltorio(maneja)->cliente.chat(a_std(env, texto)) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jobjectArray JNICALL Java_com_serviciosderadio_talk_Nucleo_atender(JNIEnv *env, jobject,
                                                                             jlong maneja) {
    if (envoltorio(maneja) == nullptr) return a_array(env, {});
    std::vector<std::string> lineas;
    envoltorio(maneja)->cliente.atender(
        [&lineas](const std::string &linea) { lineas.push_back(linea); });
    return a_array(env, lineas);
}

JNIEXPORT jboolean JNICALL Java_com_serviciosderadio_talk_Nucleo_enviarAudio(JNIEnv *env, jobject,
                                                                             jlong maneja,
                                                                             jshortArray datos,
                                                                             jint cuantas) {
    if (envoltorio(maneja) == nullptr || datos == nullptr) return JNI_FALSE;
    std::vector<int16_t> muestras(static_cast<size_t>(cuantas));
    env->GetShortArrayRegion(datos, 0, cuantas, reinterpret_cast<jshort *>(muestras.data()));
    return envoltorio(maneja)->cliente.enviar_audio(muestras.data(), muestras.size()) ? JNI_TRUE
                                                                                     : JNI_FALSE;
}

JNIEXPORT jint JNICALL Java_com_serviciosderadio_talk_Nucleo_sacarAudio(JNIEnv *env, jobject,
                                                                        jlong maneja,
                                                                        jshortArray destino) {
    if (envoltorio(maneja) == nullptr || destino == nullptr) return 0;
    auto *e = envoltorio(maneja);
    std::lock_guard<std::mutex> guard(e->candado);
    if (e->recibido.empty()) return 0;
    jsize largo = env->GetArrayLength(destino);
    size_t cuantas = std::min(static_cast<size_t>(largo), e->recibido.size());
    env->SetShortArrayRegion(destino, 0, static_cast<jsize>(cuantas),
                             reinterpret_cast<const jshort *>(e->recibido.data()));
    e->recibido.erase(e->recibido.begin(), e->recibido.begin() + static_cast<long>(cuantas));
    return static_cast<jint>(cuantas);
}

JNIEXPORT void JNICALL Java_com_serviciosderadio_talk_Nucleo_cerrar(JNIEnv *, jobject,
                                                                    jlong maneja) {
    if (envoltorio(maneja) != nullptr) envoltorio(maneja)->cliente.cerrar();
}

JNIEXPORT void JNICALL Java_com_serviciosderadio_talk_Nucleo_liberar(JNIEnv *, jobject,
                                                                     jlong maneja) {
    if (envoltorio(maneja) == nullptr) return;
    envoltorio(maneja)->cliente.cerrar();
    delete envoltorio(maneja);
}

} // extern "C"
