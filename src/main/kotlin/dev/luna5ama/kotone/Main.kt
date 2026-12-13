package dev.luna5ama.kotone

import dev.luna5ama.kotone.utils.Vec2f
import dev.luna5ama.kotone.utils.cent
import dev.luna5ama.kotone.utils.clamp
import dev.luna5ama.kotone.utils.hz
import kotlinx.coroutines.*
import kotlinx.coroutines.channels.Channel
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.*
import java.util.concurrent.atomic.AtomicBoolean
import javax.sound.midi.MidiSystem
import javax.sound.midi.ShortMessage
import javax.sound.sampled.AudioFormat
import javax.sound.sampled.AudioSystem
import javax.sound.sampled.DataLine
import javax.sound.sampled.SourceDataLine
import kotlin.math.PI
import kotlin.math.max
import kotlin.math.pow
import kotlin.random.Random

const val PI_F = PI.toFloat()

val ENCODING = AudioFormat.Encoding.PCM_SIGNED
val SAMPLE_RATE_I = 44100
val SAMPLE_RATE = SAMPLE_RATE_I.toFloat()
val CHANNELS = 2
val SAMPLE_DEPTH = 16
val MIDI_PATH = "Piano Fantasia _ Song for Denise _wide putin_.mid"


fun main(args: Array<String>) {
    runBlocking {
        val format = AudioFormat(
            ENCODING,
            SAMPLE_RATE,
            SAMPLE_DEPTH,
            CHANNELS,
            SAMPLE_DEPTH / 8 * CHANNELS,
            SAMPLE_RATE,
            false
        )
        val info = DataLine.Info(SourceDataLine::class.java, format)
        val line = AudioSystem.getLine(info) as SourceDataLine
        val bufferSmps = 512
        val bufferSize = bufferSmps * (SAMPLE_DEPTH / 8) * 2

        line.open(format, bufferSize)
        line.start()

        val closing = AtomicBoolean(false)

        Thread {
            if (readlnOrNull() != null) closing.set(true)
        }.start()

        val srD = SAMPLE_RATE.toDouble()
        val midiSeq = readMidi(MIDI_PATH)

        val sampleLengthMicro = 1_000_000.0 / SAMPLE_RATE
        val sampleLengthMilli = 1_000.0 / SAMPLE_RATE
        var counter = 0L

        val dataBufferCount = 3
        val frontBuffers = Channel<ByteBuffer>(dataBufferCount)
        val backBuffers = Channel<ByteBuffer>(dataBufferCount)

        repeat(dataBufferCount) {
            frontBuffers.send(ByteBuffer.allocate(bufferSize).order(ByteOrder.LITTLE_ENDIAN))
        }

        val synthInput = SynthInput()


        class NoteData(val startC: Long, val notes: Array<List<SynthInput.Note>>)

        val noteDataBuffer = Channel<NoteData>(3)

        launch(Dispatchers.Default) {
            while (!closing.get()) {
                val startC = counter
                val notes = Array(bufferSmps) {
                    val c = counter++
                    val time = c * sampleLengthMicro
                    synthInput.smpCtr = c
                    synthInput.maxReleaseLength = (0.5f * SAMPLE_RATE).toLong()

                    while (midiSeq.isNotEmpty() && midiSeq.peek().time <= time) {
                        val event = midiSeq.poll()
                        synthInput[event.track, event.note] = event.velocity
                    }

                   synthInput.collectNotes()
                }
                noteDataBuffer.send(NoteData(startC, notes))
            }
        }

        launch(Dispatchers.Default) {
            while (!closing.get()) {
                val oscillator = buildOscillator()
                val writeBuffer = backBuffers.receive()
                val noteData = noteDataBuffer.receive()

                launch {
                    coroutineScope {
                        noteData.notes.forEachIndexed { i, notes ->
                            val c = noteData.startC + i
                            var sum = Vec2f.ZERO

                            launch(Dispatchers.Default) {
                                notes.forEach {
                                    var adsrAmp = 1.0f

                                    val attackLength = (c - it.startTime) * sampleLengthMilli
                                    val a = (attackLength / 25.0).pow(0.1)
                                    adsrAmp *= clamp(a * a, 0.0, 1.0).toFloat()

                                    if (it.releaseTime != -1L) {
                                        val releaseLength = (c - it.releaseTime) * sampleLengthMilli
                                        val r = releaseLength / 200.0
                                        adsrAmp *= clamp(1.0 - r, 0.0, 1.0).toFloat()
                                    }

                                    if (adsrAmp < 0.001f) return@forEach

                                    val freq = MidiFreqTable[it.note]
                                    val phase = c / srD

                                    sum += oscillator.f2(
                                        phase.toFloat(),
                                        freq
                                    ) * (it.velocity / 127.0f).pow(1.5f) * adsrAmp
                                }

                                writeBuffer.putFloatAsInt16(i * 4, sum.x)
                                writeBuffer.putFloatAsInt16(i * 4 + 2, sum.y)
                            }
                        }
                    }

                    frontBuffers.send(writeBuffer)
                }
            }
        }

        withContext(Dispatchers.IO) {
            while (!closing.get()) {
                val buffer = frontBuffers.receive()
                val arr = buffer.array()
                line.write(arr, 0, bufferSize)
                backBuffers.send(buffer)
            }
        }

        line.drain()
        line.close()
    }
}

class UpdateEvent(val time: Long, val track: Int, val note: Int, val velocity: Int) : Comparable<UpdateEvent> {
    override fun compareTo(other: UpdateEvent): Int {
        var c = time.compareTo(other.time)
        if (c != 0) return c
        return System.identityHashCode(this).compareTo(System.identityHashCode(other))
    }
}

private fun readMidi(fileName: String): PriorityQueue<UpdateEvent> {
    val sequence = MidiSystem.getSequence(File(fileName))
    val noteSequence = PriorityQueue<UpdateEvent>()
    val tickMicro = sequence.microsecondLength / sequence.tickLength

    for ((trackIdx, track) in sequence.tracks.withIndex()) {
        for (i in 0..<track.size()) {
            val event = track[i]
            val shortMessage = (event.message as? ShortMessage) ?: continue
            if (shortMessage.command != ShortMessage.NOTE_ON && shortMessage.command != ShortMessage.NOTE_OFF) continue

            val time = event.tick * tickMicro

            val note = shortMessage.data1

            if (shortMessage.channel == 10 || shortMessage.channel == 9) continue

            if (shortMessage.command == ShortMessage.NOTE_ON) {
                noteSequence.add(UpdateEvent(time, trackIdx, note, shortMessage.data2))
            } else {
                noteSequence.add(UpdateEvent(time, trackIdx, note, -1))
            }
        }
    }

    return noteSequence
}

fun buildOscillator(): Oscillator {
    val n = 4
    val randomp = Random(999)
    val pans = (-n..n).map { (((it + n.toDouble()) % 3) - 1) }
    val freqs = (-n..n).map { it / n.toDouble() }
    val phases = (-n..n).map { randomp.nextDouble() }
    val ampMain = 1.0 / n * 0.05

    return (pans.indices.map {
        Oscillator.SAW {
            pan = pans[it] * 1.0
            freq *= 1.0 + freqs[it] * 0.002
            phase = phases[it]
            amp = 1.0 * ampMain
        } + Oscillator.SAW {
            pan = pans[it] * 1.5
            freq *= 1.0 + freqs[it] * 0.01
            phase = phases[it]
            amp = 0.8 * ampMain
        } + Oscillator.SAW {
            pan = pans[it] * 2.0
            freq *= 2.0 + freqs[it] * 0.02
            phase = phases[it]
            amp = 0.5 * ampMain
        }
    }.combined()) {
        freq { x, f ->
            val vibrato = Oscillator.SINE.f(x, 8.0f).cent * 0.004f
            val fuzz = Oscillator.SINE.f(x, 64.0f).cent * 0.0005f
            (f.hz + vibrato + fuzz).hz
        }
    }
}


fun ByteBuffer.putFloatAsInt16(v: Float): ByteBuffer {
    return putShort(v.toInt16())
}

fun ByteBuffer.putFloatAsInt16(pos: Int, v: Float): ByteBuffer {
    return putShort(pos, v.toInt16())
}

fun Float.toInt16(): Short {
    val v = this * 0.5 + 0.5
    return ((v * 65535.0).toInt() - 32768).toShort()
}