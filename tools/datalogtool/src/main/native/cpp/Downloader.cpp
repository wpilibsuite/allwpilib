// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "Downloader.hpp"

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

#include <algorithm>
#include <filesystem>
#include <format>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <imgui.h>
#include <imgui_stdlib.h>

#include "Sftp.hpp"
#include "wpi/glass/Storage.hpp"
#include "wpi/gui/portable-file-dialogs.h"
#include "wpi/util/StringExtras.hpp"
#include "wpi/util/fs.hpp"

Downloader::Downloader(wpi::glass::Storage& storage)
    : m_serverTeam{storage.GetString("serverTeam", "robot.local")},
      m_remoteDir{storage.GetString("remoteDir", "/home/systemcore/logs")},
      m_username{storage.GetString("username", "systemcore")},
      m_password{"systemcore"},
      m_localDir{storage.GetString("localDir")},
      m_deleteAfter{storage.GetBool("deleteAfter", true)},
      m_thread{[this] { ThreadMain(); }} {}

Downloader::~Downloader() {
  {
    std::scoped_lock lock{m_mutex};
    m_state = STATE_EXIT;
  }
  m_cv.notify_all();
  m_thread.join();
}

void Downloader::DisplayConnect() {
  // IP or Team Number text box
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
  ImGui::InputText("Team Number / Address", &m_serverTeam);

  // Username/password
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
  ImGui::InputText("Username", &m_username);
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
  ImGui::InputText("Password", &m_password, ImGuiInputTextFlags_Password);

  // Connect button
  if (ImGui::Button("Connect")) {
    m_state = STATE_CONNECTING;
    m_cv.notify_all();
  }
}

void Downloader::DisplayDisconnectButton() {
  if (ImGui::Button("Disconnect")) {
    m_state = STATE_DISCONNECTING;
    m_cv.notify_all();
  }
}

void Downloader::DisplayRemoteDirSelector() {
  ImGui::SameLine();
  if (ImGui::Button("Refresh")) {
    m_state = STATE_GET_FILES;
    m_cv.notify_all();
  }

  ImGui::SameLine();
  if (ImGui::Button("Deselect All")) {
    for (auto&& download : m_fileList) {
      download.selected = false;
    }
  }

  ImGui::SameLine();
  if (ImGui::Button("Select All")) {
    for (auto&& download : m_fileList) {
      download.selected = true;
    }
  }

  // Remote directory text box
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 20);
  if (ImGui::InputText("Remote Dir", &m_remoteDir,
                       ImGuiInputTextFlags_EnterReturnsTrue)) {
    m_state = STATE_GET_FILES;
    m_cv.notify_all();
  }

  // List directories
  for (auto&& dir : m_dirList) {
    if (ImGui::Selectable(dir.c_str())) {
      if (dir == "..") {
        if (m_remoteDir.ends_with('/')) {
          m_remoteDir.resize(m_remoteDir.size() - 1);
        }
        m_remoteDir = wpi::util::rsplit(m_remoteDir, '/').first;
        if (m_remoteDir.empty()) {
          m_remoteDir = "/";
        }
      } else {
        if (!m_remoteDir.ends_with('/')) {
          m_remoteDir += '/';
        }
        m_remoteDir += dir;
      }
      m_state = STATE_GET_FILES;
      m_cv.notify_all();
    }
  }
}

void Downloader::DisplayLocalDirSelector() {
  // Local directory text / select button
  if (ImGui::Button("Select Download Folder...")) {
    m_localDirSelector =
        std::make_unique<pfd::select_folder>("Select Download Folder");
  }
  ImGui::TextUnformatted(m_localDir.c_str());

  // Delete after download (checkbox)
  ImGui::Checkbox("Delete after download", &m_deleteAfter);

  // Download button
  if (!m_localDir.empty()) {
    if (ImGui::Button("Download")) {
      m_state = STATE_DOWNLOAD;
      m_cv.notify_all();
    }
  }

  ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(180, 0, 0, 255));
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(210, 0, 0, 255));
  ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(255, 0, 0, 255));
  if (ImGui::Button("Delete WITHOUT Downloading")) {
    ImGui::OpenPopup("DeleteConfirm");
  }
  ImGui::PopStyleColor(3);
  if (ImGui::BeginPopup("DeleteConfirm")) {
    ImGui::TextUnformatted("Are you sure? This will NOT download the files");
    if (ImGui::Button("DELETE")) {
      m_state = STATE_DELETE;
      m_cv.notify_all();
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) {
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }
}

size_t Downloader::DisplayFiles() {
  // List of files (multi-select) (changes to progress bar for downloading)
  size_t fileCount = 0;
  if (ImGui::BeginTable(
          "files", 3,
          ImGuiTableFlags_Borders | ImGuiTableFlags_SizingStretchProp)) {
    ImGui::TableSetupColumn("File");
    ImGui::TableSetupColumn("Size");
    ImGui::TableSetupColumn(
        (m_state == STATE_DOWNLOAD || m_state == STATE_DOWNLOAD_DONE ||
         m_state == STATE_DELETE || m_state == STATE_DELETE_DONE)
            ? "Status"
            : "Selected");
    ImGui::TableHeadersRow();
    for (auto&& file : m_fileList) {
      if ((m_state == STATE_DOWNLOAD || m_state == STATE_DOWNLOAD_DONE ||
           m_state == STATE_DELETE || m_state == STATE_DELETE_DONE) &&
          !file.selected) {
        continue;
      }

      ++fileCount;

      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(file.name.c_str());
      ImGui::TableNextColumn();
      auto sizeText = std::format("{}", file.size);
      ImGui::TextUnformatted(sizeText.c_str());
      ImGui::TableNextColumn();
      if (m_state == STATE_DOWNLOAD || m_state == STATE_DOWNLOAD_DONE) {
        if (!file.status.empty()) {
          ImGui::TextUnformatted(file.status.c_str());
        } else {
          ImGui::ProgressBar(file.complete);
        }
      } else if (m_state == STATE_DELETE || m_state == STATE_DELETE_DONE) {
        if (!file.status.empty()) {
          ImGui::TextUnformatted(file.status.c_str());
        }
      } else {
        auto checkboxLabel = std::format("##{}", file.name);
        ImGui::Checkbox(checkboxLabel.c_str(), &file.selected);
      }
    }
    ImGui::EndTable();
  }

  return fileCount;
}

void Downloader::Display() {
  if (m_localDirSelector && m_localDirSelector->ready(0)) {
    m_localDir = m_localDirSelector->result();
    m_localDirSelector.reset();
  }

  std::scoped_lock lock{m_mutex};

  if (!m_error.empty()) {
    ImGui::TextUnformatted(m_error.c_str());
  }

  switch (m_state) {
    case STATE_DISCONNECTED:
      DisplayConnect();
      break;
    case STATE_CONNECTING:
      DisplayDisconnectButton();
      ImGui::Text("Connecting to %s...", m_serverTeam.c_str());
      break;
    case STATE_DISCONNECTING:
      ImGui::TextUnformatted("Disconnecting...");
      break;
    case STATE_CONNECTED:
    case STATE_GET_FILES:
      DisplayDisconnectButton();
      DisplayRemoteDirSelector();
      if (DisplayFiles() > 0) {
        DisplayLocalDirSelector();
      }
      break;
    case STATE_DOWNLOAD:
    case STATE_DOWNLOAD_DONE:
      DisplayDisconnectButton();
      DisplayFiles();
      if (m_state == STATE_DOWNLOAD_DONE) {
        if (ImGui::Button("Download complete!")) {
          m_state = STATE_GET_FILES;
          m_cv.notify_all();
        }
      }
      break;
    case STATE_DELETE:
    case STATE_DELETE_DONE:
      DisplayDisconnectButton();
      DisplayFiles();
      if (m_state == STATE_DELETE_DONE) {
        if (ImGui::Button("Deletion complete!")) {
          m_state = STATE_GET_FILES;
          m_cv.notify_all();
        }
      }
      break;
    default:
      break;
  }
}

void Downloader::ThreadMain() {
  std::unique_ptr<sftp::Session> session;

  std::unique_lock lock{m_mutex};
  auto disconnect = [&] {
    lock.unlock();
    session.reset();
    lock.lock();
    if (m_state != STATE_EXIT) {
      m_state = STATE_DISCONNECTED;
    }
  };

  while (m_state != STATE_EXIT) {
    m_cv.wait(lock, [&] {
      return m_state == STATE_CONNECTING || m_state == STATE_DISCONNECTING ||
             m_state == STATE_GET_FILES || m_state == STATE_DOWNLOAD ||
             m_state == STATE_DELETE || m_state == STATE_EXIT;
    });
    m_error.clear();
    try {
      switch (m_state) {
        case STATE_CONNECTING: {
          std::string host = m_serverTeam;
          if (auto team = wpi::util::parse_integer<unsigned int>(host, 10)) {
            host = std::format("10.{}.{}.2", *team / 100, *team % 100);
          }
          auto username = m_username;
          auto password = m_password;
          lock.unlock();
          try {
            session =
                std::make_unique<sftp::Session>(host, 22, username, password);
          } catch (...) {
            lock.lock();
            throw;
          }
          lock.lock();
          if (m_state != STATE_CONNECTING) {
            break;
          }
          [[fallthrough]];
        }
        case STATE_GET_FILES: {
          std::string dir = m_remoteDir;
          std::vector<sftp::DirectoryEntry> fileList;
          lock.unlock();
          try {
            fileList = session->ReadDir(dir);
          } catch (sftp::Exception& ex) {
            lock.lock();
            if (ex.fatal || m_state == STATE_EXIT ||
                m_state == STATE_DISCONNECTING) {
              throw;
            }
            m_error = ex.what();
            m_dirList.clear();
            m_fileList.clear();
            m_state = STATE_CONNECTED;
            break;
          }
          std::sort(
              fileList.begin(), fileList.end(),
              [](const auto& l, const auto& r) { return l.name < r.name; });
          lock.lock();
          if (m_state == STATE_EXIT || m_state == STATE_DISCONNECTING) {
            break;
          }

          m_dirList.clear();
          m_fileList.clear();
          for (auto&& entry : fileList) {
            if (entry.IsDirectory()) {
              if (entry.name != ".") {
                m_dirList.emplace_back(entry.name);
              }
            } else if (entry.IsRegularFileWithSize() &&
                       entry.name.ends_with(".wpilog")) {
              m_fileList.emplace_back(entry.name, entry.attrs.filesize);
            }
          }

          m_state = STATE_CONNECTED;
          break;
        }
        case STATE_DISCONNECTING:
          disconnect();
          break;
        case STATE_DOWNLOAD: {
          for (auto&& file : m_fileList) {
            if (m_state != STATE_DOWNLOAD) {
              // user aborted
              break;
            }
            if (!file.selected) {
              continue;
            }

            auto remoteFilename =
                std::format("{}{}{}", m_remoteDir,
                            m_remoteDir.ends_with('/') ? "" : "/", file.name);
            auto localFilename = fs::path{m_localDir} / file.name;
            uint64_t fileSize = file.size;

            lock.unlock();

            // open local file
            std::error_code ec;
            fs::file_t of = fs::OpenFileForWrite(localFilename, ec,
                                                 fs::CD_CreateNew, fs::OF_None);
            if (ec) {
              // failed to open
              lock.lock();
              file.status = ec.message();
              continue;
            }
            int ofd = fs::FileToFd(of, ec, fs::OF_None);
            if (ofd == -1 || ec) {
              // failed to convert to fd
              lock.lock();
              file.status = ec.message();
              continue;
            }

            try {
              uint64_t total = 0;
              session->ReadFile(
                  remoteFilename, fileSize, [&](std::span<const char> data) {
                    if (write(ofd, data.data(), data.size()) !=
                        static_cast<int64_t>(data.size())) {
                      throw sftp::Exception{"error writing local file", false};
                    }
                    total += data.size();
                    std::scoped_lock progressLock{m_mutex};
                    if (m_state != STATE_DOWNLOAD) {
                      throw sftp::Exception{"download canceled", false};
                    }
                    file.complete = static_cast<float>(total) / fileSize;
                  });

              // close local file
              if (close(ofd) != 0) {
                ofd = -1;
                fs::remove(localFilename, ec);
                throw sftp::Exception{"error closing local file", false};
              }
              ofd = -1;

              // delete remote file (if enabled)
              if (m_deleteAfter) {
                session->Unlink(remoteFilename);
              }
            } catch (sftp::Exception& ex) {
              if (ofd != -1) {
                // close local file and delete it (due to failure)
                close(ofd);
                fs::remove(localFilename, ec);
              }
              lock.lock();
              file.status = ex.what();
              if (ex.fatal) {
                throw;
              }
              continue;
            }
            lock.lock();
            file.complete = 1.0f;
          }
          if (m_state == STATE_DOWNLOAD) {
            m_state = STATE_DOWNLOAD_DONE;
          }
          break;
        }
        case STATE_DELETE: {
          for (auto&& file : m_fileList) {
            if (m_state != STATE_DELETE) {
              // user aborted
              break;
            }
            if (!file.selected) {
              continue;
            }

            auto remoteFilename =
                std::format("{}{}{}", m_remoteDir,
                            m_remoteDir.ends_with('/') ? "" : "/", file.name);

            lock.unlock();
            try {
              session->Unlink(remoteFilename);
            } catch (sftp::Exception& ex) {
              lock.lock();
              file.status = ex.what();
              if (ex.fatal) {
                throw;
              }
              continue;
            }
            lock.lock();
            file.status = "Deleted";
          }
          if (m_state == STATE_DELETE) {
            m_state = STATE_DELETE_DONE;
          }
          break;
        }
        default:
          break;
      }
    } catch (sftp::Exception& ex) {
      m_error = ex.what();
      disconnect();
    }
  }
}
