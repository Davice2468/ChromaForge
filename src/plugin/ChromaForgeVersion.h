/* ChromaForge - shared plug-in version.
 *
 * Included by the PiPL resource source (ChromaForgePiPL.r) and by
 * ChromaForgePlugin.cpp, so the version in the PiPL and the value returned in
 * PF_OutData::my_version can never diverge. After Effects refuses to load an
 * effect when both disagree ("falsche Version").
 *
 * CF_PF_VERSION must stay a plain integer literal: Adobe's PiPLtool only parses
 * simple resource expressions, not shift/mask macros. The plug-in asserts at
 * compile time that the literal equals PF_VERSION(CF_VERSION_MAJOR, ...).
 *
 * Encoding (PF_VERSION in AE_Effect.h):
 *   bits 26-29  high part of the major version
 *   bits 19-21  low part of the major version
 *   bits 15-18  minor version
 *   bits 11-14  bug-fix version
 *   bits  9-10  stage (0 develop, 1 alpha, 2 beta, 3 release)
 *   bits  0-8   build
 */
#pragma once

#define CF_VERSION_MAJOR 1
#define CF_VERSION_MINOR 1
#define CF_VERSION_BUG 0
#define CF_VERSION_STAGE 3 /* PF_Stage_RELEASE */
#define CF_VERSION_BUILD 1

/* PF_VERSION(1, 1, 0, PF_Stage_RELEASE, 1) */
#define CF_PF_VERSION 558593
