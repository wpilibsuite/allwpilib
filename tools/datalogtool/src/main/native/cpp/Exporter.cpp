// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "Exporter.hpp"

#include <stdint.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <format>
#include <functional>
#include <future>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_stdlib.h>

#include "App.hpp"
#include "CsvExport.hpp"
#include "wpi/datalog/DataLogReaderThread.hpp"
#include "wpi/glass/Storage.hpp"
#include "wpi/gui/portable-file-dialogs.h"
#include "wpi/util/Base64.hpp"
#include "wpi/util/MemoryBuffer.hpp"
#include "wpi/util/StringExtras.hpp"
#include "wpi/util/fs.hpp"
#include "wpi/util/mutex.hpp"
#include "wpi/util/raw_ostream.hpp"

namespace {
struct InputFile {
  explicit InputFile(wpi::log::DataLogReader reader);

  InputFile(std::string_view filename, std::string_view status)
      : filename{filename},
        stem{fs::path{filename}.stem().string()},
        status{status} {}

  ~InputFile();

  std::string filename;
  std::string stem;
  std::shared_ptr<wpi::log::DataLogReaderThread> datalog;
  // Declared before the future so the flag outlives the discovery worker.
  std::atomic_bool cancelDiscovery{false};
  std::future<dlt::CsvFieldDiscovery> discovery;
  std::optional<dlt::CsvFieldDiscovery> fields;
  bool resolveSelection = false;
  std::string status;
  bool highlight = false;
};

struct ExportFile {
  std::string stem;
  std::shared_ptr<wpi::log::DataLogReaderThread> datalog;
  std::vector<std::string_view> names;
  dlt::CsvFieldMap fields;
};

struct Selection {
  bool any = false;
  bool all = true;

  void Include(Selection other) {
    any |= other.any;
    all &= other.all;
  }
};

struct Entry;

struct EntryTreeNode {
  explicit EntryTreeNode(std::string_view name) : name{name} {}
  std::string name;
  Entry* entry = nullptr;
  bool* field = nullptr;
  std::vector<EntryTreeNode> children;
  Selection selection;
};

struct Entry {
  explicit Entry(const wpi::log::StartRecordData& srd)
      : name{srd.name}, type{srd.type}, metadata{srd.metadata} {}

  std::string name;
  std::string type;
  std::string metadata;
  std::set<InputFile*> inputFiles;
  bool typeConflict = false;
  bool metadataConflict = false;
  bool fieldsChanged = false;
  std::map<dlt::CsvFieldPath, bool> fieldSelection;
  std::vector<EntryTreeNode> fields;
  // Whole-entry selections include plain values and newly discovered fields.
  Selection selection{true, true};

  void SetSelected(bool checked);
  void RebuildFields();
};
}  // namespace

static bool gExpandFields = false;
static bool gSelectionChanged = true;
static bool gInputsChanged = false;
static wpi::util::mutex gEntriesMutex;
static std::map<std::string, std::unique_ptr<Entry>, std::less<>> gEntries;
static std::vector<EntryTreeNode> gEntryTree;
static std::map<std::string, std::unique_ptr<InputFile>, std::less<>>
    gInputFiles;

// must be called with gEntriesMutex held
static void RebuildEntryTree() {
  gSelectionChanged = true;
  gEntryTree.clear();
  std::vector<std::string_view> parts;
  for (auto& kv : gEntries) {
    parts.clear();
    // split on first : if one is present
    auto [prefix, mainpart] = wpi::util::split(kv.first, ':');
    if (mainpart.empty() || prefix.contains('/')) {
      mainpart = kv.first;
    } else {
      parts.emplace_back(prefix);
    }
    for (auto part : mainpart | std::views::split('/')) {
      if (!part.empty()) {
        parts.emplace_back(part);
      }
    }

    // ignore a raw "/" key
    if (parts.empty()) {
      continue;
    }

    // get to leaf
    auto nodes = &gEntryTree;
    for (auto part : parts | std::views::take(parts.size() - 1)) {
      auto it =
          std::find_if(nodes->begin(), nodes->end(),
                       [&](const auto& node) { return node.name == part; });
      if (it == nodes->end()) {
        nodes->emplace_back(part);
        it = nodes->end() - 1;
      }
      nodes = &it->children;
    }

    auto it = std::find_if(nodes->begin(), nodes->end(), [&](const auto& node) {
      return node.name == parts.back();
    });
    if (it == nodes->end()) {
      nodes->emplace_back(parts.back());
      it = nodes->end() - 1;
    }
    it->entry = kv.second.get();
  }
}

static Selection RefreshSelection(std::vector<EntryTreeNode>& tree,
                                  std::optional<bool> select = {});

void Entry::SetSelected(bool checked) {
  selection = {checked, checked};
  RefreshSelection(fields, checked);
}

// Each input has its own schemas and array lengths. Show the union of its
// fields with the other inputs, preserving choices for paths still present.
void Entry::RebuildFields() {
  if (!fieldsChanged) {
    return;
  }
  // After a log closes, even an unexpanded export needs to know whether
  // any selected path still exists. Keep the choices until that scan ends.
  bool pending = false;
  for (auto* file : inputFiles) {
    if (!file->fields) {
      pending = true;
      if (selection.any && !selection.all) {
        file->resolveSelection = true;
      }
    }
  }
  if (pending) {
    return;
  }
  fieldsChanged = false;
  fields.clear();
  auto previous = std::exchange(fieldSelection, {});
  for (auto* file : inputFiles) {
    auto it = file->fields->find(name);
    if (it == file->fields->end()) {
      continue;
    }
    for (const auto& path : it->second.paths) {
      auto old = previous.find(path);
      fieldSelection.emplace(
          path, old == previous.end() ? selection.all : old->second);
    }
  }

  // Paths are sorted, so a common prefix is always the last child.
  for (auto& [path, checked] : fieldSelection) {
    auto* nodes = &fields;
    EntryTreeNode* leaf = nullptr;
    for (const auto& part : path) {
      auto label = dlt::CsvFieldLabel(part);
      if (nodes->empty() || nodes->back().name != label) {
        nodes->emplace_back(label);
      }
      leaf = &nodes->back();
      nodes = &leaf->children;
    }
    leaf->field = &checked;
  }
  // Losing the last unchecked field must not select plain values. Preserve
  // the whole-entry choice and refresh only which selected fields remain.
  selection.any = fields.empty() ? selection.all : RefreshSelection(fields).any;
  gSelectionChanged = true;
}

static bool NeedsFields(const InputFile& file) {
  return file.datalog && !file.fields &&
         (gExpandFields || file.resolveSelection);
}

static void UpdateFields() {
  for (auto& [stem, file] : gInputFiles) {
    if (!NeedsFields(*file) || !file->datalog->IsDone()) {
      continue;
    }
    if (!file->discovery.valid()) {
      file->discovery =
          std::async(std::launch::async,
                     [log = file->datalog, cancel = &file->cancelDiscovery] {
                       return dlt::DiscoverCsvFields(*log, cancel);
                     });
    }
    if (file->discovery.wait_for(std::chrono::seconds{0}) ==
        std::future_status::ready) {
      std::scoped_lock lock{gEntriesMutex};
      file->fields = file->discovery.get();
      for (auto& [name, paths] : *file->fields) {
        gEntries.find(name)->second->fieldsChanged = true;
      }
      // Even a file with no fields can complete a pending rebuild.
      gInputsChanged = true;
    }
  }
}

static bool AreInputsIndexed() {
  return std::ranges::all_of(gInputFiles, [](const auto& file) {
    return !file.second->datalog || file.second->datalog->IsDone();
  });
}

static bool AreInputsReady() {
  return !gInputsChanged && AreInputsIndexed() &&
         std::ranges::none_of(gInputFiles, [](const auto& file) {
           return NeedsFields(*file.second);
         });
}

InputFile::InputFile(wpi::log::DataLogReader reader)
    : filename{reader.GetBufferIdentifier()},
      stem{fs::path{filename}.stem().string()} {
  auto addEntry = [this](auto&, const wpi::log::StartRecordData& srd) {
    std::scoped_lock lock{gEntriesMutex};
    auto it = gEntries.find(srd.name);
    if (it == gEntries.end()) {
      it = gEntries.emplace(srd.name, std::make_unique<Entry>(srd)).first;
      RebuildEntryTree();
    } else {
      if (it->second->type != srd.type) {
        it->second->typeConflict = true;
      }
      if (it->second->metadata != srd.metadata) {
        it->second->metadataConflict = true;
      }
    }
    it->second->inputFiles.emplace(this);
  };
  datalog = std::make_shared<wpi::log::DataLogReaderThread>(std::move(reader),
                                                            addEntry);
}

InputFile::~InputFile() {
  // The last future from std::async waits for the worker on destruction.
  cancelDiscovery.store(true, std::memory_order_relaxed);
  if (gShutdown || !datalog) {
    return;
  }
  // Stop a reader that's still adding entries before removing them.
  datalog.reset();
  std::scoped_lock lock{gEntriesMutex};
  for (auto& [name, entry] : gEntries) {
    if (entry->inputFiles.erase(this)) {
      entry->fieldsChanged = true;
    }
  }
  gInputsChanged = true;
}

// A reader still indexing another log can add a reference to an entry
// after its last known input closes. Wait before discarding its selection.
static void RefreshEntries() {
  if (!gInputsChanged || !AreInputsIndexed()) {
    return;
  }
  gInputsChanged = false;
  std::scoped_lock lock{gEntriesMutex};
  bool changed = false;
  for (auto it = gEntries.begin(); it != gEntries.end();) {
    if (it->second->inputFiles.empty()) {
      it = gEntries.erase(it);
      changed = true;
    } else {
      it->second->RebuildFields();
      ++it;
    }
  }
  if (changed) {
    RebuildEntryTree();
  }
}

static std::unique_ptr<InputFile> LoadDataLog(std::string_view filename) {
  auto fileBuffer = wpi::util::MemoryBuffer::GetFile(filename);
  if (!fileBuffer) {
    return std::make_unique<InputFile>(
        filename,
        std::format("Could not open file: {}", fileBuffer.error().message()));
  }

  wpi::log::DataLogReader reader{std::move(*fileBuffer)};
  if (!reader.IsValid()) {
    return std::make_unique<InputFile>(filename, "Not a valid datalog file");
  }

  return std::make_unique<InputFile>(std::move(reader));
}

void AddInputFile(std::string_view filename) {
  // Don't allow duplicates.
  std::string stem = fs::path{filename}.stem().string();
  if (gInputFiles.find(stem) == gInputFiles.end()) {
    gInputFiles.emplace(std::move(stem), LoadDataLog(filename));
  }
}

void DisplayInputFiles() {
  static std::unique_ptr<pfd::open_file> dataFileSelector;

  UpdateFields();

  SetNextWindowPos(ImVec2{0, 20}, ImGuiCond_FirstUseEver);
  SetNextWindowSize(ImVec2{375, 230}, ImGuiCond_FirstUseEver);
  if (ImGui::Begin("Input Files")) {
    if (ImGui::Button("Open File(s)...")) {
      dataFileSelector = std::make_unique<pfd::open_file>(
          "Select Data Log", "",
          std::vector<std::string>{"DataLog Files", "*.wpilog"},
          pfd::opt::multiselect);
    }
    ImGui::BeginTable(
        "Input Files", 3,
        ImGuiTableFlags_Borders | ImGuiTableFlags_SizingStretchProp);
    ImGui::TableSetupColumn("File");
    ImGui::TableSetupColumn("Status");
    ImGui::TableSetupColumn("X", ImGuiTableColumnFlags_WidthFixed |
                                     ImGuiTableColumnFlags_NoHeaderLabel |
                                     ImGuiTableColumnFlags_NoHeaderWidth);
    ImGui::TableHeadersRow();
    for (auto it = gInputFiles.begin(); it != gInputFiles.end();) {
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      if (it->second->highlight) {
        ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0,
                               IM_COL32(0, 64, 0, 255));
        it->second->highlight = false;
      }
      ImGui::TextUnformatted(it->first.c_str());
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", it->second->filename.c_str());
      }

      ImGui::TableNextColumn();
      if (it->second->datalog) {
        ImGui::Text("%u records, %u entries%s",
                    it->second->datalog->GetNumRecords(),
                    it->second->datalog->GetNumEntries(),
                    !it->second->datalog->IsDone() ? " (working)"
                    : NeedsFields(*it->second)     ? " (scanning fields)"
                                                   : "");
      } else {
        ImGui::TextUnformatted(it->second->status.c_str());
      }

      ImGui::TableNextColumn();
      ImGui::PushID(it->first.c_str());
      if (ImGui::SmallButton("X")) {
        it = gInputFiles.erase(it);
      } else {
        ++it;
      }
      ImGui::PopID();
    }
    ImGui::EndTable();
  }
  ImGui::End();

  RefreshEntries();

  // Load data file(s)
  if (dataFileSelector && dataFileSelector->ready(0)) {
    auto result = dataFileSelector->result();
    for (auto&& filename : result) {
      AddInputFile(filename);
    }
    dataFileSelector.reset();
  }
}

// Aggregate selection for the tree. A group toggle also applies to hidden
// fields, while a refresh preserves each entry's whole-entry choice.
static Selection RefreshSelection(std::vector<EntryTreeNode>& tree,
                                  std::optional<bool> select) {
  Selection result;
  for (auto& node : tree) {
    if (node.field) {
      if (select) {
        *node.field = *select;
      }
      result.Include({*node.field, *node.field});
    }
    if (node.entry) {
      auto& entry = *node.entry;
      if (select) {
        entry.SetSelected(*select);
      }
      result.Include(gExpandFields
                         ? entry.selection
                         : Selection{entry.selection.any, entry.selection.any});
    }
    if (!node.children.empty()) {
      node.selection = RefreshSelection(node.children, select);
      result.Include(node.selection);
    }
  }
  return result;
}

// ImGui hides text after ## and resets the ID at ###. Keep literal map keys
// separate from their widget IDs, including keys that name a subtree.
static std::string LiteralId(std::string_view name) {
  return "##key_" + wpi::util::Base64Encode(name);
}

static bool EmitCheckbox(const std::string& name, bool* checked) {
  if (!name.contains("##")) {
    return ImGui::Checkbox(name.c_str(), checked);
  }
  bool changed = ImGui::Checkbox(LiteralId(name).c_str(), checked);
  ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
  ImGui::TextUnformatted(name.c_str());
  if (ImGui::IsItemClicked()) {
    *checked = !*checked;
    return true;
  }
  return changed;
}

static bool EmitGroup(const std::string& name, Selection& selection,
                      std::vector<EntryTreeNode>& children, bool& changed) {
  auto id = name.contains("##") ? LiteralId(name) : name;
  auto label = std::format("##check_{}", id);
  bool checked = selection.all;
  ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, selection.any && !checked);
  if (ImGui::Checkbox(label.c_str(), &checked)) {
    selection = RefreshSelection(children, checked);
    changed = true;
  }
  ImGui::PopItemFlag();
  ImGui::SameLine();
  return ImGui::TreeNodeEx(id.c_str(), ImGuiTreeNodeFlags_SpanFullWidth, "%s",
                           name.c_str());
}

static void EmitChildren(std::vector<EntryTreeNode>& children, bool& changed);

static void EmitEntry(const std::string& name, Entry& entry, bool& changed) {
  ImGui::TableNextColumn();
  bool open = false;
  if (gExpandFields && !entry.fields.empty()) {
    open = EmitGroup(name, entry.selection, entry.fields, changed);
  } else if (EmitCheckbox(name, &entry.selection.any)) {
    entry.SetSelected(entry.selection.any);
    changed = true;
  }
  if (ImGui::IsItemHovered() && gInputFiles.size() > 1) {
    for (auto inputFile : entry.inputFiles) {
      inputFile->highlight = true;
    }
  }

  ImGui::TableNextColumn();
  if (entry.typeConflict) {
    ImGui::TextUnformatted("(Inconsistent)");
    if (ImGui::IsItemHovered()) {
      ImGui::BeginTooltip();
      for (auto inputFile : entry.inputFiles) {
        if (auto info = inputFile->datalog->GetEntry(entry.name)) {
          ImGui::Text("%s: %s", inputFile->stem.c_str(),
                      std::string{info->type}.c_str());
        }
      }
      ImGui::EndTooltip();
    }
  } else {
    ImGui::TextUnformatted(entry.type.c_str());
  }

  ImGui::TableNextColumn();
  if (entry.metadataConflict) {
    ImGui::TextUnformatted("(Inconsistent)");
    if (ImGui::IsItemHovered()) {
      ImGui::BeginTooltip();
      for (auto inputFile : entry.inputFiles) {
        if (auto info = inputFile->datalog->GetEntry(entry.name)) {
          ImGui::Text("%s: %s", inputFile->stem.c_str(),
                      std::string{info->metadata}.c_str());
        }
      }
      ImGui::EndTooltip();
    }
  } else {
    ImGui::TextUnformatted(entry.metadata.c_str());
  }
  if (open) {
    bool fieldsChanged = false;
    EmitChildren(entry.fields, fieldsChanged);
    if (fieldsChanged) {
      // Checking every field individually still selects only those fields.
      entry.selection = {RefreshSelection(entry.fields).any, false};
      changed = true;
    }
  }
}

static void EmitEntryTree(std::vector<EntryTreeNode>& tree, bool& changed) {
  for (auto& node : tree) {
    if (node.entry) {
      EmitEntry(node.name, *node.entry, changed);
    }
    if (node.field) {
      ImGui::TableNextColumn();
      if (EmitCheckbox(node.name, node.field)) {
        changed = true;
      }
      ImGui::TableNextColumn();
      ImGui::TableNextColumn();
    }
    if (!node.children.empty()) {
      // A log entry and a group of other entries may share a name.
      if (node.entry || node.field) {
        ImGui::PushID(1);
      }
      ImGui::TableNextColumn();
      bool open = EmitGroup(node.name, node.selection, node.children, changed);
      ImGui::TableNextColumn();
      ImGui::TableNextColumn();
      if (open) {
        EmitChildren(node.children, changed);
      }
      if (node.entry || node.field) {
        ImGui::PopID();
      }
    }
  }
}

static void EmitChildren(std::vector<EntryTreeNode>& children, bool& changed) {
  // ImGui hashes successive labels as concatenated text. Separate path
  // components with a binary zero so pos.x and posx have distinct IDs.
  ImGui::PushID(0);
  EmitEntryTree(children, changed);
  ImGui::PopID();
  ImGui::TreePop();
}

static void RefreshGroupsIfChanged() {
  if (gSelectionChanged) {
    RefreshSelection(gEntryTree);
    gSelectionChanged = false;
  }
}

void DisplayEntries() {
  SetNextWindowPos(ImVec2{380, 20}, ImGuiCond_FirstUseEver);
  SetNextWindowSize(ImVec2{540, 365}, ImGuiCond_FirstUseEver);
  if (ImGui::Begin("Entries")) {
    static bool treeView = true;
    if (ImGui::BeginPopupContextItem()) {
      ImGui::MenuItem("Tree View", "", &treeView);
      ImGui::EndPopup();
    }
    std::scoped_lock lock{gEntriesMutex};
    ImGui::BeginTable(
        "Entries", 3,
        ImGuiTableFlags_Borders | ImGuiTableFlags_SizingStretchProp);
    ImGui::TableSetupColumn("Name");
    ImGui::TableSetupColumn("Type");
    ImGui::TableSetupColumn("Metadata");
    ImGui::TableHeadersRow();
    RefreshGroupsIfChanged();
    // A group may gain more descendants until every log has been scanned.
    ImGui::BeginDisabled(gExpandFields && !AreInputsReady());
    if (treeView) {
      EmitEntryTree(gEntryTree, gSelectionChanged);
    } else {
      for (auto&& kv : gEntries) {
        EmitEntry(kv.first, *kv.second, gSelectionChanged);
      }
    }
    ImGui::EndDisabled();
    RefreshGroupsIfChanged();
    ImGui::EndTable();
  }
  ImGui::End();
}

static wpi::util::mutex gExportMutex;
static std::vector<std::string> gExportErrors;
static std::atomic_int gExportCount{0};

// Snapshot the selection and keep the log buffers alive for the worker.
static std::vector<ExportFile> GetExportFiles() {
  std::scoped_lock lock{gEntriesMutex};
  std::vector<ExportFile> files;
  for (auto& [stem, input] : gInputFiles) {
    auto& file = files.emplace_back(stem, input->datalog);
    if (!file.datalog) {
      continue;
    }
    file.datalog->ForEachEntryName([&](const auto& entry) {
      auto it = gEntries.find(entry.name);
      if (it == gEntries.end() || !it->second->selection.any) {
        return;
      }
      file.names.emplace_back(entry.name);
      if (!gExpandFields || it->second->fields.empty()) {
        return;
      }
      auto found = input->fields->find(entry.name);
      // Only a whole-entry selection can fall back to a single column.
      // A partial selection may have no matching fields in this file.
      if (it->second->selection.all &&
          (found == input->fields->end() || found->second.hasPlainValues)) {
        return;
      }
      auto& selected = file.fields[entry.name];
      if (found != input->fields->end()) {
        for (const auto& path : found->second.paths) {
          if (it->second->fieldSelection.at(path)) {
            selected.emplace(path);
          }
        }
      }
    });
  }
  return files;
}

static void ExportCsv(std::vector<ExportFile> files,
                      std::string_view outputFolder, int style,
                      int64_t timestampFuzziness) {
  fs::path outPath{outputFolder};
  for (auto&& f : files) {
    if (f.datalog) {
      std::error_code ec;
      auto of = fs::OpenFileForWrite(
          outPath / fs::path{f.stem}.replace_extension("csv"), ec,
          fs::CD_CreateNew, fs::OF_Text);
      if (ec) {
        std::scoped_lock lock{gExportMutex};
        gExportErrors.emplace_back(std::format("{}: {}", f.stem, ec.message()));
        ++gExportCount;
        continue;
      }
      wpi::util::raw_fd_ostream os{fs::FileToFd(of, ec, fs::OF_Text), true};
      dlt::ExportCsvFile(*f.datalog, os, f.names, style == 1,
                         timestampFuzziness, std::move(f.fields));
    }
    ++gExportCount;
  }
}

void DisplayOutput(wpi::glass::Storage& storage) {
  static std::string& outputFolder = storage.GetString("outputFolder");
  static double& timestampFuzzinessMs =
      storage.GetDouble("timestampFuzzinessMs");
  static bool& expandFields = storage.GetBool("expandFields");
  static std::unique_ptr<pfd::select_folder> outputFolderSelector;

  SetNextWindowPos(ImVec2{380, 390}, ImGuiCond_FirstUseEver);
  SetNextWindowSize(ImVec2{540, 120}, ImGuiCond_FirstUseEver);
  if (ImGui::Begin("Output")) {
    if (ImGui::Button("Select Output Folder...")) {
      outputFolderSelector =
          std::make_unique<pfd::select_folder>("Select Output Folder");
    }
    ImGui::TextUnformatted(outputFolder.c_str());

    static const char* const options[] = {"List", "Table"};
    static int style = 0;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
    ImGui::Combo("Style", &style, options,
                 sizeof(options) / sizeof(const char*));

    if (style == 1) {
      ImGui::SameLine();
      ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6);
      ImGui::InputDouble("Timestamp fuzziness (ms)", &timestampFuzzinessMs, 0.0,
                         0.0, "%.6f");
      ImGui::SetItemTooltip(
          "Group consecutive changes whose timestamps span at most this "
          "duration.\n"
          "Each row uses the earliest timestamp and the last value for each "
          "field.\n"
          "Zero merges only identical timestamps.");
      ImGui::Checkbox("Expand struct and protobuf fields", &expandFields);
      ImGui::SetItemTooltip(
          "Choose fields in Entries to write one column per field.\n"
          "Arrays and repeated fields use zero-based indices.\n"
          "Missing fields leave blank cells.");
    }
    if (gExpandFields != (style == 1 && expandFields)) {
      std::scoped_lock lock{gEntriesMutex};
      gExpandFields = style == 1 && expandFields;
      gSelectionChanged = true;
    }
    // Truncate to whole milliseconds so conversion back to nanoseconds stays
    // within int64_t range, even after floating-point rounding.
    constexpr int64_t MAX_TIMESTAMP_FUZZINESS_MS =
        std::numeric_limits<int64_t>::max() / 1'000'000;
    if (!std::isfinite(timestampFuzzinessMs)) {
      timestampFuzzinessMs = 0;
    }
    timestampFuzzinessMs =
        std::clamp(timestampFuzzinessMs, 0.0,
                   static_cast<double>(MAX_TIMESTAMP_FUZZINESS_MS));

    static std::future<void> exporter;
    static int exportTotal = 0;
    bool showExport = !gInputFiles.empty() && !outputFolder.empty();
    if (style == 1 && showExport) {
      ImGui::SameLine();
    }
    ImGui::BeginDisabled(!AreInputsReady() || gExportCount != exportTotal);
    if (showExport && ImGui::Button("Export CSV")) {
      exportTotal = static_cast<int>(gInputFiles.size());
      gExportCount = 0;
      gExportErrors.clear();
      exporter = std::async(
          std::launch::async, ExportCsv, GetExportFiles(), outputFolder, style,
          static_cast<int64_t>(std::round(timestampFuzzinessMs * 1'000'000.0)));
    }
    ImGui::EndDisabled();
    if (exporter.valid()) {
      ImGui::SameLine();
      ImGui::Text("Exported %d/%d", gExportCount.load(), exportTotal);
    }
    {
      std::scoped_lock lock{gExportMutex};
      for (auto&& err : gExportErrors) {
        ImGui::TextUnformatted(err.c_str());
      }
    }
  }
  ImGui::End();

  if (outputFolderSelector && outputFolderSelector->ready(0)) {
    outputFolder = outputFolderSelector->result();
    outputFolderSelector.reset();
  }
}
