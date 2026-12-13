package dev.luna5ama.kotone.utils

import it.unimi.dsi.fastutil.ints.Int2ObjectMap
import it.unimi.dsi.fastutil.ints.Int2ObjectOpenHashMap

inline fun <V> Int2ObjectMap.FastEntrySet<V>.forEachFast(action: (Int2ObjectMap.Entry<V>) -> Unit) {
    val it = this.fastIterator()
    while (it.hasNext()) {
        action(it.next())
    }
}

inline fun <V> Int2ObjectOpenHashMap<V>.forEachFast(action: (Int2ObjectMap.Entry<V>) -> Unit) {
    this.int2ObjectEntrySet().forEachFast(action)
}