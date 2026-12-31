/// @file handles_test.inl
/// @brief FileSystem file-handle test.

/// @brief Verifies whole-file helpers and reader, writer, and read/write handle contracts.
void testWholeFileHelpersAndHandles(TestSupport::Context &context, const std::filesystem::path &root)
{
    const std::filesystem::path file = root / "handles" / "stream.txt";

    // Verify whole-file helpers and their byte counts.
    const auto write = FileSystem::writeAllText(file, "abc");
    static_cast<void>(context.expectTrue("writeAllText succeeds", write.ok()));
    if(write.hasValue())
    {
        static_cast<void>(context.expectEq("writeAllText byte count", std::size_t{3}, write.value().bytesWritten));
    }

    const auto append = FileSystem::appendText(file, "def");
    static_cast<void>(context.expectTrue("appendText succeeds", append.ok()));
    if(append.hasValue())
    {
        static_cast<void>(context.expectEq("appendText byte count", std::size_t{3}, append.value().bytesWritten));
    }

    const auto text = FileSystem::readAllText(file);
    static_cast<void>(context.expectTrue("readAllText succeeds", text.ok()));
    if(text.ok())
    {
        static_cast<void>(context.expectEq("readAllText sees appended content", std::string{"abcdef"}, text.value()));
    }

    // Verify read/write handle positioning and close behavior.
    FileSystem::File fileHandle;
    const auto openStatus = fileHandle.open(
        file,
        FileSystem::Types::File::OpenOptions{
            .access = FileSystem::Types::File::Access::ReadWrite,
            .mode = FileSystem::Types::File::OpenMode::OpenExisting,
            .initialPosition = FileSystem::Types::File::InitialPosition::End});

    if(!expectStatus(context, "File open succeeds", openStatus))
    {
        return;
    }

    const auto endPosition = fileHandle.position();
    static_cast<void>(context.expectTrue("File position succeeds", endPosition.ok()));
    if(endPosition.ok())
    {
        static_cast<void>(context.expectEq("File::InitialPosition::End seeks to EOF", std::uint64_t{6}, endPosition.value()));
    }

    const auto handleWrite = fileHandle.write(bytesOf("g"));
    static_cast<void>(context.expectTrue("File write succeeds", handleWrite.ok()));
    if(handleWrite.hasValue())
    {
        static_cast<void>(context.expectEq("File write byte count", std::size_t{1}, handleWrite.value().bytesWritten));
    }
    static_cast<void>(context.expectTrue("File close succeeds", fileHandle.close().ok()));

    const auto updated = FileSystem::readAllText(file);
    static_cast<void>(context.expectTrue("readAllText after File write succeeds", updated.ok()));
    if(updated.ok())
    {
        static_cast<void>(context.expectEq("File write updated content", std::string{"abcdefg"}, updated.value()));
    }

    // Verify append-only writer seek restrictions.
    FileSystem::FileWriter appendWriter;
    const auto appendOpen =
        appendWriter.open(file, FileSystem::Types::File::WriterOpenOptions{.mode = FileSystem::Types::File::WriterMode::AppendExisting});

    if(!expectStatus(context, "append writer opens", appendOpen))
    {
        return;
    }

    static_cast<void>(context.expectFalse("append writer is not seekable", appendWriter.canSeek()));
    static_cast<void>(context.expectEq("append writer position is NotSeekable", ErrorCode::NotSeekable, appendWriter.position().status().code()));
    static_cast<void>(context.expectEq(
        "append writer seek is NotSeekable",
        ErrorCode::NotSeekable,
        appendWriter.seek(0, IO::Types::SeekOrigin::Begin).status().code()));
    static_cast<void>(context.expectTrue("append writer writes", appendWriter.write(bytesOf("h")).ok()));
    static_cast<void>(context.expectTrue("append writer closes", appendWriter.close().ok()));

    const auto appendUpdated = FileSystem::readAllText(file);
    static_cast<void>(context.expectTrue("readAllText after append writer succeeds", appendUpdated.ok()));
    if(appendUpdated.ok())
    {
        static_cast<void>(context.expectEq("append writer adds content at EOF", std::string{"abcdefgh"}, appendUpdated.value()));
    }

    // Resizing restores positions that still fit and clamps those past the new end.
    FileSystem::File resizeHandle;
    if(!expectStatus(
           context,
           "resize handle opens",
           resizeHandle.open(file, FileSystem::Types::File::OpenOptions{.access = FileSystem::Types::File::Access::ReadWrite})))
    {
        return;
    }
    static_cast<void>(context.expectTrue("resize handle seeks", resizeHandle.seek(2, IO::Types::SeekOrigin::Begin).ok()));
    static_cast<void>(context.expectTrue("grow succeeds", resizeHandle.resize(10).ok()));
    auto position = resizeHandle.position();
    static_cast<void>(context.expectTrue("grow restores prior position", position.ok() && position.value() == 2));
    static_cast<void>(context.expectTrue("shrink above position succeeds", resizeHandle.resize(3).ok()));
    position = resizeHandle.position();
    static_cast<void>(context.expectTrue("shrink restores fitting position", position.ok() && position.value() == 2));
    static_cast<void>(context.expectTrue("shrink below position succeeds", resizeHandle.resize(1).ok()));
    position = resizeHandle.position();
    static_cast<void>(context.expectTrue("shrink clamps position to new end", position.ok() && position.value() == 1));
    static_cast<void>(context.expectTrue("resize handle closes", resizeHandle.close().ok()));

    FileSystem::File readOnly;
    if(expectStatus(
           context,
           "read-only handle opens",
           readOnly.open(file, FileSystem::Types::File::OpenOptions{.access = FileSystem::Types::File::Access::Read})))
    {
        static_cast<void>(context.expectEq("read-only resize is denied", ErrorCode::PermissionDenied, readOnly.resize(0).status().code()));
        static_cast<void>(context.expectTrue("read-only handle closes", readOnly.close().ok()));
    }
}
