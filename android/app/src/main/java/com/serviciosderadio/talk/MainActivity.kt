package com.serviciosderadio.talk

import android.Manifest
import android.content.pm.PackageManager
import android.media.AudioFormat
import android.media.AudioRecord
import android.media.AudioTrack
import android.media.MediaRecorder
import android.os.Bundle
import android.text.InputType
import android.view.View
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import android.widget.ToggleButton
import androidx.appcompat.app.AppCompatActivity
import androidx.core.app.ActivityCompat
import androidx.core.content.ContextCompat

/**
 * Aplicación de Android de Servicios de Radio Talk.
 *
 * Todo con controles nativos, que son los que TalkBack lee bien: etiquetas antes
 * de cada campo, botones de verdad y el foco donde toca. El audio va con
 * AudioRecord y AudioTrack, y el resto lo hace el mismo núcleo en C++ que usa la
 * aplicación de Windows.
 */
class MainActivity : AppCompatActivity() {

    private var maneja = 0L
    private var administrador = false

    private lateinit var campoEstado: TextView
    private lateinit var campoServidor: EditText
    private lateinit var campoUsuario: EditText
    private lateinit var campoClave: EditText
    private lateinit var botonConectar: Button
    private lateinit var listaSalas: LinearLayout
    private lateinit var campoNuevaSala: EditText
    private lateinit var botonCrear: Button
    private lateinit var campoChat: TextView
    private lateinit var campoMensaje: EditText
    private lateinit var botonEnviar: Button
    private lateinit var botonHablar: ToggleButton
    private lateinit var campoAudio: TextView

    private var grabadora: AudioRecord? = null
    private var pista: AudioTrack? = null
    private var hilo: Thread? = null
    @Volatile private var vivo = true
    @Volatile private var hablando = false
    @Volatile private var enSala = false
    @Volatile private var conectado = false
    @Volatile private var codec = "pcm16e"
    private val micro = ShortArray(320)
    private val altavoz = ShortArray(3840)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        maneja = Nucleo.nuevo()

        val raiz = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(24, 24, 24, 24)
        }
        val scroll = ScrollView(this).apply { addView(raiz) }

        campoEstado = TextView(this).apply {
            text = getString(R.string.sin_conectar)
            textSize = 18f
        }
        raiz.addView(campoEstado)

        campoServidor = campo(raiz, getString(R.string.servidor), "pruebas.serviciosderadio.com",
                InputType.TYPE_CLASS_TEXT)
        campoUsuario = campo(raiz, getString(R.string.usuario), "", InputType.TYPE_CLASS_TEXT)
        campoClave = campo(raiz, getString(R.string.clave), "",
                InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_PASSWORD)

        botonConectar = Button(this).apply {
            text = getString(R.string.conectar)
            setOnClickListener { conectar() }
        }
        raiz.addView(botonConectar)

        raiz.addView(titulo(getString(R.string.salas)))
        listaSalas = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        raiz.addView(listaSalas)

        campoNuevaSala = campo(raiz, getString(R.string.nueva_sala), "", InputType.TYPE_CLASS_TEXT)
        botonCrear = Button(this).apply {
            text = getString(R.string.crear_sala)
            setOnClickListener { crearSala() }
        }
        raiz.addView(botonCrear)

        raiz.addView(titulo(getString(R.string.chat)))
        campoChat = TextView(this).apply {
            textSize = 16f
            contentDescription = getString(R.string.chat)
        }
        raiz.addView(campoChat)
        campoMensaje = campo(raiz, getString(R.string.mensaje), "", InputType.TYPE_CLASS_TEXT)
        botonEnviar = Button(this).apply {
            text = getString(R.string.enviar)
            setOnClickListener { enviarChat() }
        }
        raiz.addView(botonEnviar)

        botonHablar = ToggleButton(this).apply {
            textOn = getString(R.string.hablando)
            textOff = getString(R.string.hablar)
            isEnabled = false
            setOnCheckedChangeListener { _, activo ->
                hablando = activo
                if (activo) pedirPermisoMicrofono()
            }
        }
        raiz.addView(botonHablar)

        campoAudio = TextView(this).apply { textSize = 14f }
        raiz.addView(campoAudio)

        setContentView(scroll)
        arrancarHilo()
    }

    private fun titulo(texto: String) = TextView(this).apply {
        text = texto
        textSize = 20f
        setPadding(0, 24, 0, 4)
    }

    private fun campo(padre: LinearLayout, etiqueta: String, valor: String,
                      tipo: Int): EditText {
        padre.addView(TextView(this).apply {
            text = etiqueta
            textSize = 16f
            setPadding(0, 12, 0, 0)
        })
        val entrada = EditText(this).apply {
            setText(valor)
            inputType = tipo
            textSize = 18f
            contentDescription = etiqueta
            isSingleLine = true
        }
        padre.addView(entrada)
        return entrada
    }

    // ---------- conexión ----------

    private fun conectar() {
        val host = campoServidor.text.toString().trim()
                .removePrefix("https://").removePrefix("http://").trimEnd('/')
                .substringBefore(':')
                .ifEmpty { "pruebas.serviciosderadio.com" }
        val usuario = campoUsuario.text.toString().trim()
        val clave = campoClave.text.toString()
        if (usuario.isEmpty() || clave.isEmpty()) {
            campoEstado.text = getString(R.string.faltan_datos)
            return
        }
        // La red va fuera del hilo de la pantalla, que si no se queda congelada
        // mientras se resuelve el nombre del servidor y se conecta.
        campoEstado.text = getString(R.string.conectando)
        botonConectar.isEnabled = false
        Thread {
            val okConectar = Nucleo.conectar(maneja, host, 9444)
            val okEntrar = okConectar && Nucleo.entrar(maneja, usuario, clave)
            val admin = okEntrar && Nucleo.administrador(maneja)
            val salas = if (okEntrar) Nucleo.listar(maneja) else emptyArray<String>()
            runOnUiThread {
                botonConectar.isEnabled = true
                when {
                    !okConectar -> campoEstado.text = getString(R.string.no_conecta, host)
                    !okEntrar -> campoEstado.text = getString(R.string.credenciales)
                    else -> {
                        administrador = admin
                        conectado = true
                        campoEstado.text = getString(R.string.conectado, usuario)
                        mostrarSalas(salas)
                    }
                }
            }
        }.start()
    }

    private fun mostrarSalas(salas: Array<String>) {
        listaSalas.removeAllViews()
        for (linea in salas) {
            // Cada linea es: SALA <nombre> <publica|privada> <personas> <codec>
            val partes = linea.split(" ")
            if (partes.size < 2) continue
            val nombre = partes[1]
            val boton = Button(this).apply {
                text = getString(R.string.entrar_en, linea.removePrefix("SALA "))
                contentDescription = text
                setOnClickListener { entrarEnSala(nombre) }
            }
            listaSalas.addView(boton)
        }
    }

    private fun entrarEnSala(nombre: String) {
        Thread {
            val dentro = Nucleo.unirse(maneja, nombre)
            val formato = if (dentro) Nucleo.codec(maneja) else codec
            runOnUiThread {
                if (!dentro) {
                    campoEstado.text = getString(R.string.no_entra, nombre)
                    return@runOnUiThread
                }
                codec = formato
                enSala = true
                botonHablar.isEnabled = true
                campoEstado.text = getString(R.string.en_sala, nombre)
                abrirAudio()
            }
        }.start()
    }

    private fun crearSala() {
        val nombre = campoNuevaSala.text.toString().trim()
        if (nombre.isEmpty()) return
        botonCrear.isEnabled = false
        Thread {
            val creada = Nucleo.crear(maneja, nombre, true)
            val salas = if (creada) Nucleo.listar(maneja) else emptyArray<String>()
            runOnUiThread {
                botonCrear.isEnabled = true
                if (creada) {
                    campoNuevaSala.setText("")
                    mostrarSalas(salas)
                    campoEstado.text = getString(R.string.sala_creada, nombre)
                } else {
                    campoEstado.text = getString(R.string.no_crea)
                }
            }
        }.start()
    }

    private fun enviarChat() {
        val texto = campoMensaje.text.toString()
        if (texto.isEmpty()) return
        Nucleo.chat(maneja, texto)
        campoMensaje.setText("")
    }

    // ---------- audio ----------

    private fun pedirPermisoMicrofono() {
        if (ContextCompat.checkSelfPermission(this, Manifest.permission.RECORD_AUDIO)
            != PackageManager.PERMISSION_GRANTED) {
            ActivityCompat.requestPermissions(this, arrayOf(Manifest.permission.RECORD_AUDIO), 1)
        }
    }

    private fun frecuencia(): Int = if (codec.startsWith("pcm48")) 48000 else 16000
    private fun canalesSala(): Int = if (codec.endsWith("e")) 2 else 1

    private fun abrirAudio() {
        cerrarAudio()
        val frecuencia = frecuencia()
        val canales = canalesSala()
        pista = AudioTrack.Builder()
            .setAudioFormat(
                AudioFormat.Builder()
                    .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                    .setSampleRate(frecuencia)
                    .setChannelMask(
                        if (canales == 2) AudioFormat.CHANNEL_OUT_STEREO
                        else AudioFormat.CHANNEL_OUT_MONO)
                    .build())
            .setTransferMode(AudioTrack.MODE_STREAM)
            .setBufferSizeInBytes(frecuencia / 10 * canales * 2)
            .build()
        pista?.play()

        if (ContextCompat.checkSelfPermission(this, Manifest.permission.RECORD_AUDIO)
            == PackageManager.PERMISSION_GRANTED) {
            val minimo = AudioRecord.getMinBufferSize(
                frecuencia, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT)
            grabadora = AudioRecord(
                MediaRecorder.AudioSource.VOICE_COMMUNICATION,
                frecuencia, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT,
                maxOf(minimo, 320 * 8))
            grabadora?.startRecording()
        }
        campoAudio.text = getString(R.string.audio_listo, frecuencia, canales)
    }

    private fun cerrarAudio() {
        try {
            grabadora?.stop()
        } catch (_: Exception) {
        }
        grabadora?.release()
        grabadora = null
        try {
            pista?.stop()
        } catch (_: Exception) {
        }
        pista?.release()
        pista = null
    }

    private fun arrancarHilo() {
        hilo = Thread {
            val paquete = ShortArray(3840)
            while (vivo) {
                if (maneja != 0L && conectado) {
                    val lineas = Nucleo.atender(maneja)
                    if (lineas.isNotEmpty()) {
                        runOnUiThread { lineas.forEach(::procesarLinea) }
                    }
                    if (enSala) {
                        val cuantas = Nucleo.sacarAudio(maneja, paquete)
                        if (cuantas > 0) pista?.write(paquete, 0, cuantas)
                        if (hablando) enviarMicrofono()
                    }
                }
                Thread.sleep(20)
            }
        }.also { it.start() }
    }

    private fun enviarMicrofono() {
        val entrada = grabadora ?: return
        val leidas = entrada.read(micro, 0, micro.size)
        if (leidas <= 0) return
        val muestras = convertir(micro, leidas)
        Nucleo.enviarAudio(maneja, muestras, muestras.size)
    }

    /** Pasa los 20 ms del micrófono (mono, 16 o 48 kHz) al formato de la sala. */
    private fun convertir(origen: ShortArray, cuantas: Int): ShortArray {
        val canales = canalesSala()
        val factor = if (frecuencia() == 48000 && cuantas <= 320) 3 else 1
        val salida = ShortArray(cuantas * factor * canales)
        for (i in 0 until cuantas) {
            for (k in 0 until factor) {
                val valor = origen[i]
                for (c in 0 until canales) salida[(i * factor + k) * canales + c] = valor
            }
        }
        return salida
    }

    private fun procesarLinea(linea: String) {
        when {
            linea.startsWith("CHAT ") -> campoChat.append(linea.removePrefix("CHAT ") + "\n")
            linea.startsWith("PRIVADO ") ->
                campoChat.append(getString(R.string.privado) + linea.removePrefix("PRIVADO ") + "\n")
            linea.startsWith("EXPULSADO ") -> {
                enSala = false
                botonHablar.isEnabled = false
                cerrarAudio()
                campoEstado.text = getString(R.string.expulsado)
            }
        }
    }

    override fun onDestroy() {
        vivo = false
        hilo?.join(1000)
        cerrarAudio()
        if (maneja != 0L) {
            Nucleo.liberar(maneja)
            maneja = 0L
        }
        super.onDestroy()
    }
}
