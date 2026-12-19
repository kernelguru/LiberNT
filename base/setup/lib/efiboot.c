/*
 * PROJECT:     LiberNT Setup Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     UEFI boot files of the system partition
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#include "filesup.h"
#include "efiboot.h"

#define NDEBUG
#include <debug.h>

static
BOOLEAN
AreFilesIdentical(
    _In_ PCWSTR FirstPath,
    _In_ PCWSTR SecondPath)
{
    HANDLE FirstFile, FirstSection, SecondFile, SecondSection;
    PVOID FirstBase, SecondBase;
    ULONG FirstSize, SecondSize;
    BOOLEAN Identical = FALSE;

    if (!NT_SUCCESS(OpenAndMapFile(NULL, FirstPath, &FirstFile, &FirstSize, &FirstSection, &FirstBase, FALSE)))
        return FALSE;

    if (NT_SUCCESS(OpenAndMapFile(NULL, SecondPath, &SecondFile, &SecondSize, &SecondSection, &SecondBase, FALSE)))
    {
        Identical = (FirstSize == SecondSize) && RtlEqualMemory(FirstBase, SecondBase, FirstSize);
        UnMapAndCloseFile(SecondFile, SecondSection, SecondBase);
    }

    UnMapAndCloseFile(FirstFile, FirstSection, FirstBase);
    return Identical;
}

VOID
GetEfiBootManagerSource(
    _In_ PCUNICODE_STRING SourceRootPath,
    _Out_writes_(Chars) PWSTR Path,
    _In_ SIZE_T Chars)
{
    ASSERT(SourceRootPath->Buffer);
    ASSERT(Chars != 0);

    CombinePaths(Path, Chars, 2, SourceRootPath->Buffer, EFI_BOOT_SOURCE_MANAGER);
}

static
PCWSTR
GetEfiRemovableMediaFileName(
    _In_ PCWSTR BootManagerPath)
{
    HANDLE File, Section;
    PVOID Base;
    ULONG Size;
    PIMAGE_NT_HEADERS NtHeaders;
    USHORT Machine = IMAGE_FILE_MACHINE_UNKNOWN;

    if (!NT_SUCCESS(OpenAndMapFile(NULL, BootManagerPath, &File, &Size, &Section, &Base, FALSE)))
        return NULL;

    if (NT_SUCCESS(RtlImageNtHeaderEx(0, Base, Size, &NtHeaders)))
        Machine = NtHeaders->FileHeader.Machine;
    UnMapAndCloseFile(File, Section, Base);

    switch (Machine)
    {
        case IMAGE_FILE_MACHINE_I386:
            return L"bootia32.efi";
        case IMAGE_FILE_MACHINE_AMD64:
            return L"bootx64.efi";
        case IMAGE_FILE_MACHINE_THUMB:
            return L"bootarm.efi";
        case IMAGE_FILE_MACHINE_ARM64:
            return L"bootaa64.efi";
        case IMAGE_FILE_MACHINE_RISCV64:
            return L"bootriscv64.efi";
    }

    DPRINT1("%S is not a UEFI image of a known machine (0x%04x)\n", BootManagerPath, Machine);
    return NULL;
}

NTSTATUS
NTAPI
InstallEfiLoaderFiles(
    _In_ PCUNICODE_STRING SystemRootPath,
    _In_ PCUNICODE_STRING SourceRootPath,
    _In_ BOOLEAN KeepForeignFiles,
    _Out_opt_ PBOOLEAN ForeignFilesKept)
{
    NTSTATUS Status;
    PCWSTR FileName;
    WCHAR SrcPath[MAX_PATH];
    WCHAR DstDir[MAX_PATH];
    WCHAR DstPath[MAX_PATH];
    WCHAR OwnManagerPath[MAX_PATH];

    ASSERT(SystemRootPath->Buffer);
    ASSERT(SourceRootPath->Buffer);

    if (ForeignFilesKept)
        *ForeignFilesKept = FALSE;

    GetEfiBootManagerSource(SourceRootPath, SrcPath, ARRAYSIZE(SrcPath));
    if (!DoesFileExist(NULL, SrcPath))
        return STATUS_SUCCESS;

    FileName = GetEfiRemovableMediaFileName(SrcPath);
    if (!FileName)
        return STATUS_INVALID_IMAGE_FORMAT;

    CombinePaths(DstDir, ARRAYSIZE(DstDir), 2, SystemRootPath->Buffer, L"EFI\\BOOT");
    CombinePaths(DstPath, ARRAYSIZE(DstPath), 2, DstDir, FileName);
    CombinePaths(OwnManagerPath, ARRAYSIZE(OwnManagerPath), 2, SystemRootPath->Buffer, &EFI_BOOT_MANAGER_FILE[1]);

    if (KeepForeignFiles &&
        DoesFileExist(NULL, DstPath) &&
        !AreFilesIdentical(DstPath, OwnManagerPath))
    {
        DPRINT1("Keep %S, which belongs to another operating system\n", DstPath);
        if (ForeignFilesKept)
            *ForeignFilesKept = TRUE;
        return STATUS_SUCCESS;
    }

    Status = SetupCreateDirectory(DstDir);
    if (!NT_SUCCESS(Status))
        return Status;

    DPRINT1("Copy: %S ==> %S\n", SrcPath, DstPath);
    return SetupCopyFile(SrcPath, DstPath, FALSE);
}

/*
 * Raspberry Pi boot firmware.
 *
 * The Pi's EEPROM bootloader starts from the first FAT partition of the boot
 * disk and reads config.txt, the UEFI image and the device trees there. On an
 * SD card the image's boot partition holds them; a disk set up by Setup only
 * gets an EFI system partition, so the Pi could not start from it. When the
 * installation source carries the firmware (arm64 builds put it in
 * Windows\Boot\RPI), it is copied to the root of the EFI system partition,
 * which is the first partition and FAT32, with overlays\ beside it.
 */
static
NTSTATUS
CopyFlatDirectory(
    _In_ PCWSTR SourceDirectory,
    _In_ PCWSTR TargetDirectory,
    _In_ BOOLEAN Recurse)
{
    union
    {
        FILE_DIRECTORY_INFORMATION Info;
        UCHAR Buffer[sizeof(FILE_DIRECTORY_INFORMATION) + MAX_PATH * sizeof(WCHAR)];
    } Entry;
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    HANDLE DirectoryHandle;
    BOOLEAN RestartScan = TRUE;
    WCHAR FileName[MAX_PATH], SrcPath[MAX_PATH], DstPath[MAX_PATH];
    NTSTATUS Status, Result = STATUS_SUCCESS;

    Status = SetupCreateDirectory(TargetDirectory);
    if (!NT_SUCCESS(Status) && Status != STATUS_OBJECT_NAME_COLLISION)
        return Status;

    RtlInitUnicodeString(&Name, SourceDirectory);
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&DirectoryHandle, FILE_LIST_DIRECTORY | SYNCHRONIZE, &ObjectAttributes,
                        &IoStatusBlock, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
    if (!NT_SUCCESS(Status))
        return Status;

    for (;;)
    {
        Status = NtQueryDirectoryFile(DirectoryHandle, NULL, NULL, NULL, &IoStatusBlock,
                                      &Entry, sizeof(Entry), FileDirectoryInformation,
                                      TRUE, NULL, RestartScan);
        if (Status == STATUS_NO_MORE_FILES)
            break;
        if (!NT_SUCCESS(Status))
        {
            Result = Status;
            break;
        }
        RestartScan = FALSE;

        RtlStringCchCopyNW(FileName, ARRAYSIZE(FileName),
                           Entry.Info.FileName, Entry.Info.FileNameLength / sizeof(WCHAR));
        if (!wcscmp(FileName, L".") || !wcscmp(FileName, L".."))
            continue;

        CombinePaths(SrcPath, ARRAYSIZE(SrcPath), 2, SourceDirectory, FileName);
        CombinePaths(DstPath, ARRAYSIZE(DstPath), 2, TargetDirectory, FileName);
        if (Entry.Info.FileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            if (Recurse)
            {
                Status = CopyFlatDirectory(SrcPath, DstPath, FALSE);
                if (!NT_SUCCESS(Status))
                    Result = Status;
            }
            continue;
        }

        DPRINT1("Copy: %S ==> %S\n", SrcPath, DstPath);
        Status = SetupCopyFile(SrcPath, DstPath, FALSE);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("Copying %S failed (Status 0x%08lx)\n", SrcPath, Status);
            Result = Status;
        }
    }

    NtClose(DirectoryHandle);
    return Result;
}

NTSTATUS
NTAPI
InstallRpiFirmwareFiles(
    _In_ PCUNICODE_STRING SystemRootPath,
    _In_ PCUNICODE_STRING SourceRootPath)
{
    WCHAR SrcDir[MAX_PATH], SrcConfig[MAX_PATH], DstConfig[MAX_PATH];

    ASSERT(SystemRootPath->Buffer);
    ASSERT(SourceRootPath->Buffer);

    CombinePaths(SrcDir, ARRAYSIZE(SrcDir), 2, SourceRootPath->Buffer, RPI_FIRMWARE_SOURCE_DIR);
    CombinePaths(SrcConfig, ARRAYSIZE(SrcConfig), 2, SrcDir, L"config.txt");
    if (!DoesFileExist(NULL, SrcConfig))
        return STATUS_SUCCESS;

    /* Another system's Pi firmware on this partition is left alone. */
    CombinePaths(DstConfig, ARRAYSIZE(DstConfig), 2, SystemRootPath->Buffer, L"config.txt");
    if (DoesFileExist(NULL, DstConfig) && !AreFilesIdentical(SrcConfig, DstConfig))
    {
        DPRINT1("Keep %S, which belongs to another operating system\n", DstConfig);
        return STATUS_SUCCESS;
    }

    DPRINT1("Installing the Raspberry Pi boot firmware from %S\n", SrcDir);
    return CopyFlatDirectory(SrcDir, SystemRootPath->Buffer, TRUE);
}
