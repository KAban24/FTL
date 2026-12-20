#pragma once

// FTL portable entry points for usermode, freestanding, RTOS and kernels.
// FTL переносимые точки входа: usermode, freestanding, RTOS и ядро Linux.
//
// Every mode wraps the same ordinary function:
//   int MyMain(int argc, char** argv);
//   FTL_DEFINE_MAIN(MyMain);
// Каждый режим оборачивает обычную функцию int fn(int argc, char** argv).
//
// Mode selection / выбор режима (mutually exclusive):
//   default:                  normal user-mode main(argc, argv).
//   FTL_ENTRY_FREESTANDING:   no-CRT _start (x86_64/aarch64 Linux); fn receives
//                             kernel argc/argv and the return value becomes
//                             the process exit code. Compile without CRT
//                             (e.g. -nostdlib -static -no-pie -fno-stack-protector).
//   FTL_ENTRY_KERNEL_MODULE:  Linux module entry. If module_init/module_exit
//                             are available (caller included <linux/module.h>,
//                             or define FTL_ENTRY_KERNEL_USE_KERNEL_HEADERS to
//                             include it here), they are used; otherwise a
//                             standalone C++ fallback emits extern "C"
//                             init_module/cleanup_module wrappers.
//   FTL_ENTRY_RTOS:           void task entry (name/params configurable via
//                             FTL_ENTRY_RTOS_TASK_NAME / _TASK_PARAMS /
//                             _TASK_ATTR). FTL_DEFINE_RTOS_MAIN(taskName)
//                             calls ftl_entry_rtos_user_main(0, nullptr).
//
// Kernel contract / контракт ядра:
//   int fn(int argc, char** argv) is called as fn(0, nullptr) by init;
//   void exitFn(int argc, char** argv) is called as exitFn(0, nullptr).
//   FTL_DEFINE_KERNEL_MODULE_MAIN(fn, exitFn) takes explicit exit function;
//   FTL_DEFINE_MAIN(fn) uses an empty default exit wrapper.
//   In C++ mode without kernel headers the standalone fallback emits raw
//   init_module/cleanup_module; driver provides MODULE_INFO metadata itself.
//   В C++ без заголовков ядра fallback создаёт init_module/cleanup_module;
//   метаданные MODULE_INFO задаёт сам драйвер.
//
// RTOS contract / контракт RTOS:
//   FTL_ENTRY_RTOS maps to a void task. Default task signature is
//   void <taskName>(void*). Configure with FTL_ENTRY_RTOS_TASK_NAME,
//   FTL_ENTRY_RTOS_TASK_PARAMS, FTL_ENTRY_RTOS_TASK_ATTR.
//   TaskName can be set explicitly with FTL_DEFINE_RTOS_MAIN(taskName).
//   Explicit task needs ftl_entry_rtos_user_main(int, char**), which
//   FTL_DEFINE_MAIN(fn) generates, or use FTL_DEFINE_RTOS_TASK(taskName, fn).

#if (defined(FTL_ENTRY_FREESTANDING) + defined(FTL_ENTRY_KERNEL_MODULE) +       \
     defined(FTL_ENTRY_RTOS)) > 1
#  error "Select only one FTL entry mode"
#endif

#if defined(FTL_ENTRY_KERNEL_MODULE) &&                                           \
    defined(FTL_ENTRY_KERNEL_USE_KERNEL_HEADERS)
#  include <linux/module.h>
#endif

#ifndef FTL_ENTRY_RTOS_TASK_NAME
#  define FTL_ENTRY_RTOS_TASK_NAME ftl_rtos_task_main
#endif
#ifndef FTL_ENTRY_RTOS_TASK_PARAMS
#  define FTL_ENTRY_RTOS_TASK_PARAMS void*
#endif
#ifndef FTL_ENTRY_RTOS_TASK_ATTR
#  define FTL_ENTRY_RTOS_TASK_ATTR
#endif

#if defined(__GNUC__) || defined(__clang__)
#  define FTL_ENTRY_DETAIL_USED __attribute__((used))
#else
#  define FTL_ENTRY_DETAIL_USED
#endif

// ---------------------------------------------------------------------------
// Freestanding entry / точка входа без CRT
// ---------------------------------------------------------------------------
#if defined(__x86_64__) && defined(__linux__)
#  define FTL_ENTRY_DETAIL_FREESTANDING_ASM()                                  \
    __asm__(".text\n"                                                          \
            ".global _start\n"                                                 \
            ".type _start, @function\n"                                        \
            "_start:\n"                                                        \
            "xorl %ebp, %ebp\n"                                                \
            "movq (%rsp), %rdi\n"                                              \
            "leaq 8(%rsp), %rsi\n"                                             \
            "andq $-16, %rsp\n"                                                \
            "call ftl_entry_freestanding_call\n"                               \
            "movl %eax, %edi\n"                                                \
            "movl $60, %eax\n"                                                 \
            "syscall\n"                                                        \
            "ud2\n"                                                            \
            ".size _start, .-_start\n");
#elif defined(__aarch64__) && defined(__linux__)
#  define FTL_ENTRY_DETAIL_FREESTANDING_ASM()                                  \
    __asm__(".text\n"                                                          \
            ".global _start\n"                                                 \
            ".type _start, %function\n"                                        \
            "_start:\n"                                                        \
            "mov x29, xzr\n"                                                   \
            "mov x30, xzr\n"                                                   \
            "ldr x0, [sp]\n"                                                   \
            "add x1, sp, #8\n"                                                 \
            "bl ftl_entry_freestanding_call\n"                                 \
            "mov x8, #93\n"                                                    \
            "svc #0\n"                                                         \
            "brk #0\n"                                                         \
            ".size _start, .-_start\n");
#else
#  define FTL_ENTRY_DETAIL_FREESTANDING_ASM()                                  \
    static_assert(false, "FTL freestanding entry needs x86_64/aarch64 Linux");
#endif

#define FTL_DEFINE_FREESTANDING_MAIN(fn)                                       \
    extern "C" FTL_ENTRY_DETAIL_USED int ftl_entry_freestanding_call(          \
        int argc, char** argv) {                                               \
        return (fn)(argc, argv);                                               \
    }                                                                          \
    FTL_ENTRY_DETAIL_FREESTANDING_ASM()

#if defined(FTL_ENTRY_FREESTANDING)
#  define FTL_DEFINE_MAIN(fn) FTL_DEFINE_FREESTANDING_MAIN(fn)
#endif

// ---------------------------------------------------------------------------
// Linux kernel module entry / точка входа модуля ядра
// ---------------------------------------------------------------------------
#if defined(FTL_ENTRY_KERNEL_MODULE) || defined(__KERNEL__)
#  if defined(module_init) && defined(module_exit)
#    define FTL_ENTRY_DETAIL_KERNEL_REGISTER(initFn, exitFn)                   \
        extern "C" {                                                           \
            module_init(initFn);                                               \
            module_exit(exitFn);                                               \
        }
#  else
#    define FTL_ENTRY_DETAIL_KERNEL_REGISTER(initFn, exitFn)                   \
        extern "C" int init_module(void) { return initFn(); }                  \
        extern "C" void cleanup_module(void) { exitFn(); }
#  endif
#endif

#if defined(FTL_ENTRY_KERNEL_MODULE)
#  define FTL_DEFINE_KERNEL_MODULE_MAIN(fn, exitFn)                            \
      extern "C" {                                                             \
          static int ftl_entry_kernel_init(void) {                             \
              return (fn)(0, nullptr);                                         \
          }                                                                    \
          static void ftl_entry_kernel_exit(void) {                            \
              (exitFn)(0, nullptr);                                            \
          }                                                                    \
      }                                                                        \
      FTL_ENTRY_DETAIL_KERNEL_REGISTER(ftl_entry_kernel_init,                  \
                                       ftl_entry_kernel_exit)
#  define FTL_DEFINE_KERNEL_MODULE_MAIN_DEFAULT_EXIT(fn)                       \
      static void ftl_entry_kernel_default_exit(int, char**) {}                \
      FTL_DEFINE_KERNEL_MODULE_MAIN(fn, ftl_entry_kernel_default_exit)
#  define FTL_DEFINE_MAIN(fn) FTL_DEFINE_KERNEL_MODULE_MAIN_DEFAULT_EXIT(fn)
#endif

// ---------------------------------------------------------------------------
// RTOS task entry / точка входа задачи RTOS
// ---------------------------------------------------------------------------
#define FTL_DEFINE_RTOS_MAIN(taskName)                                         \
    FTL_ENTRY_RTOS_TASK_ATTR void taskName(FTL_ENTRY_RTOS_TASK_PARAMS) {       \
        (void)(ftl_entry_rtos_user_main)(0, nullptr);                          \
    }

#define FTL_DEFINE_RTOS_TASK(taskName, fn)                                     \
    static int ftl_entry_rtos_user_main(int argc, char** argv) {               \
        return (fn)(argc, argv);                                               \
    }                                                                          \
    FTL_DEFINE_RTOS_MAIN(taskName)

#if defined(FTL_ENTRY_RTOS)
#  define FTL_DEFINE_MAIN(fn)                                                  \
      static int ftl_entry_rtos_user_main(int argc, char** argv) {             \
          return (fn)(argc, argv);                                             \
      }                                                                        \
      FTL_DEFINE_RTOS_MAIN(FTL_ENTRY_RTOS_TASK_NAME)
#endif

// ---------------------------------------------------------------------------
// User-mode main / обычный main
// ---------------------------------------------------------------------------
#if !defined(FTL_DEFINE_MAIN)
#  define FTL_DEFINE_MAIN(fn)                                                  \
      int main(int argc, char** argv) { return (fn)(argc, argv); }
#endif

// Explicit aliases / явные алиасы.
#define FTL_MAIN(fn) FTL_DEFINE_MAIN(fn)
#define FTL_FREESTANDING_MAIN(fn) FTL_DEFINE_FREESTANDING_MAIN(fn)
#define FTL_KERNEL_MODULE_MAIN(fn, exitFn)                                     \
    FTL_DEFINE_KERNEL_MODULE_MAIN(fn, exitFn)
#define FTL_RTOS_MAIN(taskName) FTL_DEFINE_RTOS_MAIN(taskName)
