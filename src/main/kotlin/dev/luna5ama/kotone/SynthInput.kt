package dev.luna5ama.kotone

import dev.luna5ama.kotone.utils.forEachFast
import it.unimi.dsi.fastutil.ints.Int2ObjectFunction
import it.unimi.dsi.fastutil.ints.Int2ObjectOpenHashMap
import java.util.*

class SynthInput {
    var smpCtr = 0L
    var maxReleaseLength = 0L

    private val midiStates = Int2ObjectOpenHashMap<Array<Note?>>()
    private val releaseNotes = PriorityQueue<Note>()

    private fun getMidiState(channel: Int): Array<Note?> {
        return midiStates.computeIfAbsent(channel, Int2ObjectFunction { arrayOfNulls(128) })
    }

    operator fun set(channel: Int, note: Int, velocity: Int) {
        val stateArr = getMidiState(channel)

        if (velocity == -1) {
            val prev = stateArr[note] ?: return
            stateArr[note] = null
            releaseNotes.add(Note(note, prev.velocity, prev.startTime, smpCtr))
        } else {
            stateArr[note] = Note(note, velocity, smpCtr, -1L)
        }
    }

    fun collectNotes(): List<Note> {
        while (releaseNotes.isNotEmpty() && releaseNotes.peek().releaseTime + maxReleaseLength <= smpCtr) {
            releaseNotes.poll()
        }

        val notes = releaseNotes.toMutableList()
        midiStates.forEachFast {
            it.value.forEach { note ->
                if (note != null) {
                    notes.add(note)
                }
            }
        }

        return notes
    }

    class Note(val note: Int, val velocity: Int, val startTime: Long, val releaseTime: Long) : Comparable<Note> {
        override fun compareTo(other: Note): Int {
            val c = releaseTime.compareTo(other.releaseTime)
            if (c != 0) return c
            return System.identityHashCode(this).compareTo(System.identityHashCode(other))
        }
    }
}