// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/simulation/CallbackStore.hpp"

#include <memory>
#include <utility>

using namespace wpi;
using namespace wpi::sim;

void wpi::sim::CallbackStoreThunk(const char* name, void* param,
                                  const HAL_Value* value) {
  // The listener may destroy its own store. Keep its captures alive until
  // it returns, including across nested notifications.
  auto callback = static_cast<CallbackStore*>(param)->callback;
  (*callback)(name, value);
}

void wpi::sim::ConstBufferCallbackStoreThunk(const char* name, void* param,
                                             const unsigned char* buffer,
                                             unsigned int count) {
  auto callback = static_cast<CallbackStore*>(param)->constBufferCallback;
  (*callback)(name, buffer, count);
}

void wpi::sim::OpModeOptionsCallbackStoreThunk(const char* name, void* param,
                                               const HAL_OpModeOption* opmodes,
                                               int32_t count) {
  auto callback = static_cast<CallbackStore*>(param)->opModeOptionsCallback;
  (*callback)(name, {opmodes, opmodes + count});
}

CallbackStore::CallbackStore(int32_t i, NotifyCallback cb,
                             CancelCallbackNoIndexFunc ccf)
    : index(i),
      callback(std::make_shared<NotifyCallback>(std::move(cb))),
      cancelType(NoIndex) {
  this->ccnif = ccf;
}

CallbackStore::CallbackStore(int32_t i, int32_t u, NotifyCallback cb,
                             CancelCallbackFunc ccf)
    : index(i),
      uid(u),
      callback(std::make_shared<NotifyCallback>(std::move(cb))),
      cancelType(Normal) {
  this->ccf = ccf;
}

CallbackStore::CallbackStore(int32_t i, int32_t c, int32_t u, NotifyCallback cb,
                             CancelCallbackChannelFunc ccf)
    : index(i),
      channel(c),
      uid(u),
      callback(std::make_shared<NotifyCallback>(std::move(cb))),
      cancelType(Channel) {
  this->cccf = ccf;
}

CallbackStore::CallbackStore(int32_t i, ConstBufferCallback cb,
                             CancelCallbackNoIndexFunc ccf)
    : index(i),
      constBufferCallback(std::make_shared<ConstBufferCallback>(std::move(cb))),
      cancelType(NoIndex) {
  this->ccnif = ccf;
}

CallbackStore::CallbackStore(int32_t i, int32_t u, ConstBufferCallback cb,
                             CancelCallbackFunc ccf)
    : index(i),
      uid(u),
      constBufferCallback(std::make_shared<ConstBufferCallback>(std::move(cb))),
      cancelType(Normal) {
  this->ccf = ccf;
}

CallbackStore::CallbackStore(int32_t i, int32_t c, int32_t u,
                             ConstBufferCallback cb,
                             CancelCallbackChannelFunc ccf)
    : index(i),
      channel(c),
      uid(u),
      constBufferCallback(std::make_shared<ConstBufferCallback>(std::move(cb))),
      cancelType(Channel) {
  this->cccf = ccf;
}

CallbackStore::CallbackStore(int32_t u, OpModeOptionsCallback cb,
                             CancelCallbackNoIndexFunc ccf)
    : uid{u},
      opModeOptionsCallback{
          std::make_shared<OpModeOptionsCallback>(std::move(cb))},
      cancelType{NoIndex} {
  this->ccnif = ccf;
}

CallbackStore::~CallbackStore() {
  switch (cancelType) {
    case Normal:
      ccf(index, uid);
      break;
    case Channel:
      cccf(index, channel, uid);
      break;
    case NoIndex:
      ccnif(uid);
      break;
  }
}

void CallbackStore::SetUid(int32_t uid) {
  this->uid = uid;
}
