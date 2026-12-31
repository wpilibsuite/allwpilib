// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/datalog/DataLogReaderThread.hpp"

#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <upb/mem/arena.h>
#include <upb/reflection/def.h>

#include "wpi/util/StringExtras.hpp"
#include "wpi/util/print.hpp"

using namespace wpi::log;

DataLogReaderThread::~DataLogReaderThread() {
  if (m_thread.joinable()) {
    m_active = false;
    m_thread.join();
  }
}

void DataLogReaderThread::ReadMain() {
  struct Schema {
    std::string_view name;
    std::span<const uint8_t> data;
  };
  // Preserve registration order even if an entry ID is later reused.
  std::vector<Schema> schemas;
  wpi::util::SmallDenseMap<int, size_t, 8> schemaEntries;

  for (auto recordIt = m_reader.begin(), recordEnd = m_reader.end();
       recordIt != recordEnd; ++recordIt) {
    auto& record = *recordIt;
    if (!m_active) {
      break;
    }
    ++m_numRecords;
    if (record.IsStart()) {
      DataLogReaderEntry data;
      if (record.GetStartData(&data)) {
        {
          std::scoped_lock lock{m_mutex};
          auto& entryPtr = m_entriesById[data.entry];
          if (entryPtr) {
            wpi::util::print("...DUPLICATE entry ID, overriding\n");
          }
          auto [it, isNew] = m_entriesByName.emplace(data.name, data);
          if (isNew) {
            it->second.ranges.emplace_back(recordIt, recordEnd);
          }
          entryPtr = &it->second;
          if (data.type == "structschema" ||
              data.type == "proto:FileDescriptorProto") {
            schemaEntries[data.entry] = schemas.size();
            schemas.push_back({data.name, {}});
          }
        }
        sigEntryAdded(data);
      } else {
        wpi::util::print("Start(INVALID)\n");
      }
    } else if (record.IsFinish()) {
      int entry;
      if (record.GetFinishEntry(&entry)) {
        schemaEntries.erase(entry);
        std::scoped_lock lock{m_mutex};
        auto it = m_entriesById.find(entry);
        if (it == m_entriesById.end()) {
          wpi::util::print("...ID not found\n");
        } else {
          it->second->ranges.back().m_end = recordIt;
          m_entriesById.erase(it);
        }
      } else {
        wpi::util::print("Finish(INVALID)\n");
      }
    } else if (record.IsSetMetadata()) {
      wpi::log::MetadataRecordData data;
      if (record.GetSetMetadataData(&data)) {
        std::scoped_lock lock{m_mutex};
        auto it = m_entriesById.find(data.entry);
        if (it == m_entriesById.end()) {
          wpi::util::print("...ID not found\n");
        } else {
          it->second->metadata = data.metadata;
        }
      } else {
        wpi::util::print("SetMetadata(INVALID)\n");
      }
    } else if (record.IsControl()) {
      wpi::util::print("Unrecognized control record\n");
    } else {
      auto it = schemaEntries.find(record.GetEntry());
      if (it != schemaEntries.end()) {
        schemas[it->second].data = record.GetRaw();
      }
    }
  }

  // build schema databases
  struct Proto {
    std::string_view name;
    const google_protobuf_FileDescriptorProto* descriptor;
  };
  std::vector<Proto> protos;
  // The definition pool copies registered files. Keep parsed descriptors
  // only for the duration of import resolution.
  std::unique_ptr<upb_Arena, decltype(&upb_Arena_Free)> arena{upb_Arena_New(),
                                                              upb_Arena_Free};
  for (auto [name, data] : schemas) {
    // A zero-length struct schema is valid. Skip only entries with no sample.
    if (!data.data()) {
      continue;
    }
    if (auto strippedName = wpi::util::remove_prefix(name, "NT:")) {
      name = *strippedName;
    }
    if (auto typeStr = wpi::util::remove_prefix(name, "/.schema/struct:")) {
      std::string_view schema{reinterpret_cast<const char*>(data.data()),
                              data.size()};
      std::string err;
      auto desc = m_structDb.Add(*typeStr, schema, &err);
      if (!desc) {
        wpi::util::print("could not decode struct '{}' schema '{}': {}\n", name,
                         schema, err);
      }
    } else if (name.starts_with("/.schema/proto:")) {
      auto* descriptor = arena ? google_protobuf_FileDescriptorProto_parse(
                                     reinterpret_cast<const char*>(data.data()),
                                     data.size(), arena.get())
                               : nullptr;
      if (descriptor) {
        protos.push_back({name, descriptor});
      } else {
        wpi::util::print("could not decode protobuf '{}'\n", name);
      }
    }
  }

  // upb requires imports to be loaded first, even for out-of-order logs.
  while (!protos.empty()) {
    if (std::erase_if(protos, [this](const Proto& proto) {
          return m_protoDb.AddFile(proto.descriptor);
        }) == 0) {
      break;
    }
  }
  for (const auto& proto : protos) {
    wpi::util::print("could not decode protobuf '{}'\n", proto.name);
  }

  sigDone();
  m_done = true;
}
