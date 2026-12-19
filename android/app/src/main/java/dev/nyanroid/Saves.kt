package dev.nyanroid

import android.content.Context
import android.net.Uri
import java.io.File
import java.io.IOException
import java.io.InputStream
import java.io.OutputStream
import java.util.zip.ZipEntry
import java.util.zip.ZipInputStream
import java.util.zip.ZipOutputStream

/**
 * How a game's saves sit on the PC, for the zips the library exports and imports. FLAT: the files
 * themselves (save0000.nsv, global.nsv, WA2's system.nsv ...). FLOWERS: the four Flowers games keep
 * them in the game folder's save/ folder (Script.dll opens "save/config.dat" and
 * "save/savedataNN.dat" beside FLOWERS.exe; it asks Windows for the Documents folder but never uses
 * the answer), so a zip of that folder comes in and the export is one: unzipped into the game's
 * folder on the PC, the saves land where the game reads them. Nyanroid writes the same bytes the
 * PC does, so they move both ways.
 */
enum class SaveLayout {
    FLAT, FLOWERS;

    companion object {
        /** The layout of a game by its engine's name ([NativeBridge.detectEngine]). */
        fun of(engine: String?): SaveLayout = if (engine == "Innocent Grey") FLOWERS else FLAT
    }
}

/**
 * A game's saves: one folder in app storage per game folder (the game folder itself is read-only),
 * holding the save slots and the global data (settings, read text, unlocked extras). The library
 * exports it as a zip and imports one back.
 */
object Saves {
    /** Flowers' save names as the PC writes them (Script.dll: save/config.dat, save/savedata%02d.dat). */
    private val FLOWERS_NAME = Regex("config\\.dat|savedata[0-9]{2}\\.dat", RegexOption.IGNORE_CASE)

    /** Nyanroid's own place for a story the app left in the background (ig host.hpp kResumeFile):
     *  this install's, so never exported or imported (an old one would start the game there). */
    private const val FLOWERS_RESUME = "nyanroid-resume.dat"

    /** The save folder of the game at [uri], keyed by the folder's name and the URI's hash. */
    fun dirFor(context: Context, uri: Uri): File {
        val tree = Uri.decode(uri.lastPathSegment ?: uri.toString())
        val name = tree.substringAfterLast('/').substringAfterLast(':').ifEmpty { "game" }
            .replace(Regex("[^A-Za-z0-9._ -]"), "_")
        val hash = "%08x".format(uri.toString().hashCode())
        return File(context.filesDir, "saves/$name-$hash")
    }

    /** The files a save folder holds (its subfolders' too), empty when it has none. */
    fun files(dir: File): List<File> =
        if (!dir.isDirectory) emptyList() else dir.walkTopDown().filter { it.isFile }.toList()

    /** Writes every file of [dir] into a zip, by its path inside the folder (FLOWERS: inside a save/
     *  folder, and without a half-written ".tmp" or the resume file). Returns how many. */
    fun export(dir: File, out: OutputStream, layout: SaveLayout = SaveLayout.FLAT): Int {
        val all = if (layout == SaveLayout.FLOWERS) files(dir).filter { !it.name.endsWith(".tmp") && !it.name.equals(FLOWERS_RESUME, ignoreCase = true) } else files(dir)
        ZipOutputStream(out.buffered()).use { zip ->
            for (f in all) {
                val path = f.relativeTo(dir).invariantSeparatorsPath
                val name = if (layout == SaveLayout.FLOWERS) "save/$path" else path
                zip.putNextEntry(ZipEntry(name).apply { time = f.lastModified() })
                f.inputStream().use { it.copyTo(zip) }
                zip.closeEntry()
            }
        }
        return all.size
    }

    /**
     * Replaces everything in [dir] with the files of a zip. The zip is unpacked into a folder next
     * to [dir] first, and nothing is replaced unless that succeeds: a zip with folders in it, an
     * entry that would land outside the folder (an absolute path or ".."), or a zip with no files is
     * refused. FLOWERS also takes the files inside a save/ folder (a zip of the PC game's save
     * folder, or an export of ours), writes Flowers' names in the PC's lower case, and refuses a zip
     * with neither config.dat nor a savedataNN.dat. Returns how many.
     */
    fun import(input: InputStream, dir: File, layout: SaveLayout = SaveLayout.FLAT): Int {
        val parent = dir.parentFile ?: throw IOException("no saves folder")
        parent.mkdirs()
        val staging = File(parent, ".import-${dir.name}")
        staging.deleteRecursively()
        staging.mkdirs()
        var count = 0
        try {
            ZipInputStream(input.buffered()).use { zip ->
                val root = staging.canonicalFile
                while (true) {
                    val e = zip.nextEntry ?: break
                    val name = if (layout == SaveLayout.FLOWERS) {
                        flowersName(e) ?: continue
                    } else {
                        // Save folders are flat (save0000.nsv, global.nsv, WA2's system.nsv ...): a zip
                        // with folders in it (an APK, another app's archive) is not an export of ours.
                        if (e.isDirectory || e.name.trim('/').contains('/') || e.name.contains('\\'))
                            throw IOException("not a Nyanroid save export (it contains folders)")
                        e.name
                    }
                    val target = File(staging, name).canonicalFile
                    if (!target.path.startsWith(root.path + File.separator)) throw IOException("bad entry ${e.name}")
                    target.parentFile?.mkdirs()
                    target.outputStream().use { zip.copyTo(it) }
                    if (e.time > 0) target.setLastModified(e.time)
                    count++
                }
            }
            if (count == 0) throw IOException("the zip has no files")
            if (layout == SaveLayout.FLOWERS && staging.list()?.none { FLOWERS_NAME.matches(it) } != false)
                throw IOException("no Flowers saves in it (save/config.dat or save/savedataNN.dat)")
            dir.deleteRecursively()
            if (!staging.renameTo(dir)) {
                staging.copyRecursively(dir, overwrite = true)
                staging.deleteRecursively()
            }
            return count
        } catch (e: Exception) {
            staging.deleteRecursively()
            throw e
        }
    }

    /**
     * Where a zip entry goes in a Flowers save folder: a file at the top or inside one save/ folder,
     * by its own name (Flowers' names in lower case, as the PC writes them, since Android's storage
     * tells cases apart); null for the save/ folder's own entry and for a resume file, which is
     * left out. Anything else is refused.
     */
    private fun flowersName(e: ZipEntry): String? {
        val parts = e.name.replace('\\', '/').split('/').filter { it.isNotEmpty() }
        if (e.isDirectory) {
            if (parts.size == 1 && parts[0].equals("save", ignoreCase = true)) return null
            throw IOException("not Flowers saves (it contains folders other than save)")
        }
        val name = when {
            parts.size == 1 -> parts[0]
            parts.size == 2 && parts[0].equals("save", ignoreCase = true) -> parts[1]
            else -> throw IOException("not Flowers saves (it contains folders other than save)")
        }
        if (name.equals(FLOWERS_RESUME, ignoreCase = true)) return null
        return if (FLOWERS_NAME.matches(name)) name.lowercase() else name
    }
}
