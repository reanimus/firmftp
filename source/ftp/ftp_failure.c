/* SPDX-License-Identifier: GPL-3.0-only */
#include "ftp.h"

// Keep these short enough for a transfer card. Several native errors collapse
// to DENIED or a generic I/O error, so avoid claiming the SD is full or locked.
const char *ftp_failure_reason(int reply, FtpOp operation, int result) {
  switch (result) {
    case FTP_UPLOAD_MISSING:
      return "File or folder not found";
    case FTP_UPLOAD_EXISTS:
      return "Name already in use";
    case FTP_FS_BUSY:
      return "File busy. Try again later";
    case FTP_FS_DENIED:
      return operation == FTP_RMDIR ? "Folder not empty or protected"
                                    : "Access denied. Check permissions";
    case FTP_UPLOAD_RANGE:
      return "Invalid resume position";
  }
  if (result) {
    switch (operation) {
      case FTP_UPLOAD_WRITE:
        return "Write failed. Check free space";
      case FTP_UPLOAD_SYNC:
        return "Could not save changes to SD";
      case FTP_CLOSE:
        return "Could not close file safely";
      case FTP_UPLOAD_PUBLISH:
        return "Save failed. Check SD before retrying";
      case FTP_UPLOAD_DROP:
        return "Temporary file cleanup failed";
      case FTP_DELETE:
        return "Could not delete file";
      case FTP_RMDIR:
        return "Could not remove folder";
      case FTP_MKDIR:
        return "Could not create folder";
      case FTP_RENAME:
        return "Could not rename or move";
      case FTP_READ:
      case FTP_SOURCE_READ:
        return "Could not read file";
      default:
        return "SD error. Check card before retrying";
    }
  }
  switch (reply) {
    case 425:
      return "Cannot open data connection";
    case 426:
      return "Data transfer interrupted";
    case 450:
      return "File busy. Try again later";
    case 451:
      return "Local error. Check the activity log";
    case 452:
      return "Cannot create temporary file";
    case 550:
      return "File or folder unavailable";
    case 552:
      return "File too large";
    case 554:
      return "Invalid resume position";
    default:
      return "Operation failed";
  }
}
