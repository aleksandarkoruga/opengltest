#pragma once

#include "SC_PlugIn.hpp"


// macros to grab a Buffer reference from the buffer indicated by the UGen's FIRST input
#define GET_BUF_N                                                                                                      \
    float fbufnum = ZIN0(inputIdx);                                                                                    \
    if (fbufnum < 0.f) {                                                                                               \
        fbufnum = 0.f;                                                                                                 \
    }                                                                                                                  \
    if (fbufnum != pSBuf->bufNum) {                                                                                    \
        pSBuf->bBufChanged = true;                                                                                     \
        uint32 bufnum = (int)fbufnum;                                                                                  \
        World* world = mWorld;                                                                                         \
        if (bufnum >= world->mNumSndBufs) {                                                                            \
            int localBufNum =bufnum - world->mNumSndBufs;                                                              \
            Graph* parent = mParent;                                                                                   \
            if (localBufNum <= parent->localBufNum) {                                                                  \
                pSBuf->pBuf = parent->mLocalSndBufs + localBufNum;                                                     \
            } else {                                                                                                   \
                bufnum = 0;                                                                                            \
                pSBuf->pBuf = world->mSndBufs +bufnum;                                                                 \
            }                                                                                                          \
        } else {                                                                                                       \
            pSBuf->pBuf = world->mSndBufs +bufnum;                                                                     \
        }                                                                                                              \
        pSBuf->bufNum = fbufnum;                                                                                       \
    }                                                                                                                  \
    SndBuf* buf = pSBuf->pBuf;                                                                                         \
    LOCK_SNDBUF(buf);                                                                                                  \
    float* bufData __attribute__((__unused__)) = buf->data;                                                            \
    uint32 bufChannels __attribute__((__unused__)) = buf->channels;                                                    \
    uint32 bufSamples __attribute__((__unused__)) = buf->samples;                                                      \
    uint32 bufFrames = buf->frames;                                                                                    \
    int mask __attribute__((__unused__)) = buf->mask;                                                                  \
    int guardFrame __attribute__((__unused__)) = bufFrames - 2;

#define GET_BUF_SHARED_N                                                                                               \
    float fbufnum = ZIN0(inputIdx);                                                                                    \
    if (fbufnum < 0.f) {                                                                                               \
        fbufnum = 0.f;                                                                                                 \
    }                                                                                                                  \
    if (fbufnum !=bufnum) {                                                                                            \
        pSBuf->bBufChanged = true;                                                                                     \
        uint32 bufnum = (int)fbufnum;                                                                                  \
        World* world = mWorld;                                                                                         \
        if (bufnum >= world->mNumSndBufs) {                                                                            \
            int localBufNum =bufnum - world->mNumSndBufs;                                                              \
            Graph* parent = mParent;                                                                                   \
            if (localBufNum <= parent->localBufNum) {                                                                  \
                pSBuf->pBuf = parent->mLocalSndBufs + localBufNum;                                                     \
            } else {                                                                                                   \
               bufnum = 0;                                                                                             \
                pSBuf->pBuf = world->mSndBufs +bufnum;                                                                 \
            }                                                                                                          \
        } else {                                                                                                       \
            pSBuf->pBuf = world->mSndBufs +bufnum;                                                                     \
        }                                                                                                              \
        pSBuf->bufNum = fbufnum;                                                                                       \
    }                                                                                                                  \
    const SndBuf* buf = pSBuf->pBuf;                                                                                   \
    LOCK_SNDBUF_SHARED(buf);                                                                                           \
    const float* bufData __attribute__((__unused__)) = buf->data;                                                      \
    uint32 bufChannels __attribute__((__unused__)) = buf->channels;                                                    \
    uint32 bufSamples __attribute__((__unused__)) = buf->samples;                                                      \
    uint32 bufFrames = buf->frames;                                                                                    \
    int mask __attribute__((__unused__)) = buf->mask;                                                                  \
    int guardFrame __attribute__((__unused__)) = bufFrames - 2;

#define SIMPLE_GET_BUF_N                                                                                               \
    float fbufnum = ZIN0(inputIdx);                                                                                    \
    fbufnum = sc_max(0.f, fbufnum);                                                                                    \
    if (fbufnum !=bufnum) {                                                                                            \
        pSBuf->bBufChanged = true;                                                                                     \
        uint32 bufnum = (int)fbufnum;                                                                                  \
        World* world = mWorld;                                                                                         \
        if (bufnum >= world->mNumSndBufs) {                                                                            \
            int localBufNum =bufnum - world->mNumSndBufs;                                                              \
            Graph* parent = mParent;                                                                                   \
            if (localBufNum <= parent->localBufNum) {                                                                  \
                pSBuf->pBuf = parent->mLocalSndBufs + localBufNum;                                                     \
            } else {                                                                                                   \
               bufnum = 0;                                                                                             \
                pSBuf->pBuf = world->mSndBufs +bufnum;                                                                 \
            }                                                                                                          \
        } else {                                                                                                       \
            pSBuf->pBuf = world->mSndBufs +bufnum;                                                                     \
        }                                                                                                              \
        pSBuf->bufNum = fbufnum;                                                                                       \
    }                                                                                                                  

