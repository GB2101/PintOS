#include "userprog/syscall.h"
#include <stdio.h>
#include <syscall-nr.h>
#include "devices/input.h"
#include "devices/shutdown.h"
#include "filesys/file.h"
#include "filesys/filesys.h"
#include "kernel/stdio.h"
#include "threads/interrupt.h"
#include "threads/thread.h"
#include "threads/vaddr.h"
#include "userprog/pagedir.h"
#include "userprog/process.h"

static void syscall_handler (struct intr_frame *);

static void sys_halt(void);
static void sys_exit(struct intr_frame* f);
static void sys_exec(struct intr_frame* f);
static void sys_wait(struct intr_frame* f);
static void sys_create(struct intr_frame *f);
static void sys_remove(struct intr_frame *f);
static void sys_open(struct intr_frame *f);
static void sys_filesize(struct intr_frame *f);
static void sys_read(struct intr_frame *f);
static void sys_write(struct intr_frame *f);
static void sys_seek(struct intr_frame *f);
static void sys_tell(struct intr_frame *f);
static void sys_close(struct intr_frame *f);

struct lock fs_lock;

static void exit(int status) {
  struct thread *cur = thread_current ();  
  cur->exit_code = status;

  printf ("%s: exit(%d)\n", cur->name, status);
  thread_exit ();
}

static int file_thread(struct file* file) {
  struct thread* t = thread_current();
  int fd = t->fd_next;
  t->fd_table[fd] = file;
  t->fd_next++;
  return fd;
}

static bool is_valid_fd(int fd) {
  struct thread* t = thread_current();
  return (fd >= 0 && fd < 128 && t->fd_table[fd] != NULL);
}

static struct file* get_file_thread(int fd) {
  struct thread* t = thread_current();
  return t->fd_table[fd];
}

static void close_file_thread(int fd) {
  struct thread* t = thread_current();
  struct file *file = t->fd_table[fd];
  file_close(file);
  t->fd_table[fd] = NULL;
}

//Validate a single address
static void validate_ptr(const void *ptr) {
  if (ptr == NULL ||
      !is_user_vaddr(ptr) ||
      pagedir_get_page(thread_current()->pagedir, ptr) == NULL)
  {
    exit(-1);
  }
}

//Validate each byte in a range
static void validate_stack(const void *addr, size_t size)
{
  for (size_t i = 0; i < size; i++)
    validate_ptr((const uint8_t *)addr + i);
}

//Validate each byte in a string
static void validate_string(const char *str) {
  validate_ptr(str);
  while (*str != '\0') {
	str++;
	validate_ptr(str);
  }
}

void
syscall_init (void) 
{
  intr_register_int (0x30, 3, INTR_ON, syscall_handler, "syscall");
  lock_init(&fs_lock);
}

static void
syscall_handler (struct intr_frame *f) 
{
//   printf("HEXDUMP ESP\n");

  // uint32_t *hesp = (uint32_t *) f->esp;

  // for (int i = 0; i < 8; i++) {
  //   printf("esp[%d] = 0x%x\n", i, hesp[i]);
  // }

  //Validate the stack pointer
  validate_ptr(f->esp);
  int *esp = (int *) f->esp;
  int syscall = esp[0];

  switch(syscall)
  {
	case SYS_HALT: {
	  sys_halt();
	  break;
	}
	case SYS_EXIT: {
      sys_exit(f);
      break;
    }
	case SYS_EXEC: {
	  sys_exec(f);
	  break;
	}
	case SYS_WAIT: {
      sys_wait(f);
      break;
    }
	case SYS_CREATE: {
	  sys_create(f);
	  break;
	}
	case SYS_REMOVE: {
	  sys_remove(f);
	  break;
	}
	case SYS_OPEN: {
	  sys_open(f);
	  break;
	}
	case SYS_FILESIZE: {
	  sys_filesize(f);
	  break;
	}
	case SYS_READ: {
	  sys_read(f);
	  break;
	}
    case SYS_WRITE: {
      sys_write(f);
      break;
    }
	case SYS_SEEK: {
	  sys_seek(f);
	  break;
	}
	case SYS_TELL: {
	  sys_tell(f);
	  break;
	}
	case SYS_CLOSE: {
	  sys_close(f);
	  break;
	}
    default:
    {
      printf ("System call ID is not valid!\n");
      thread_exit ();
    }
  }
  
}

static void sys_halt(void) {
	shutdown_power_off();
}

static void sys_exit(struct intr_frame* f) {
  int *esp = (int *) f->esp;
  validate_stack(esp, 4);

  int exit_code = esp[1];
  exit(exit_code);
}

static void sys_exec(struct intr_frame* f) {
  int *esp = (int *) f->esp;
  validate_stack(esp, 4);

  const char *cmd_line = (const char *) esp[1];
  validate_string(cmd_line);

  process_execute(cmd_line);
}

static void sys_wait(struct intr_frame* f) {
  int *esp = (int *) f->esp;
  validate_stack(esp, 4);

  int pid = esp[1];
  f->eax = process_wait(pid);
}

static void sys_create(struct intr_frame *f) {
  int *esp = (int *) f->esp;
  validate_stack(esp, 4);

  const char *file = (const char *) esp[1];
  unsigned initial_size = (unsigned) esp[2];

  validate_string(file);
  
  lock_acquire(&fs_lock);
  f->eax = filesys_create(file, initial_size);
  lock_release(&fs_lock);	  
}

static void sys_remove(struct intr_frame *f) {
  int *esp = (int *) f->esp;
  validate_stack(esp, 4);
  const char *file = (const char *) esp[1];

  validate_string(file);
  lock_acquire(&fs_lock);

  filesys_remove(file);
  lock_release(&fs_lock);	  
}

static void sys_open(struct intr_frame *f) {
  int *esp = (int *) f->esp;
  validate_stack(esp, 4);
  const char *filename = (const char *) esp[1];

  validate_string(filename);
  lock_acquire(&fs_lock);

  struct file* file = filesys_open(filename);
  if (file == NULL) {
  	f->eax = -1;
  } else {
    f->eax = file_thread(file);
  }
  lock_release(&fs_lock);
}

static void sys_filesize(struct intr_frame *f) {
  int *esp = (int *) f->esp;
  validate_stack(esp, 4);
  int fd = esp[1];

  if (!is_valid_fd(fd)) {
	f->eax = -1;
	return;
  }

  lock_acquire(&fs_lock);
  struct file *file = get_file_thread(fd);
  f->eax = file_length(file);
  lock_release(&fs_lock);
}

static void sys_read(struct intr_frame *f) {
  int *esp = (int *) f->esp;
  validate_stack(esp, 12);

  int fd = esp[1];
  char *buffer = (char *) esp[2];
  unsigned size = (unsigned) esp[3];

  if (size == 0) {
	f->eax = 0;
	return;
  }

  validate_ptr(buffer);
  validate_stack((const uint8_t *)buffer, size);

  if (fd == 0) {\
	/* STDIN */
	f->eax = size;
	for (unsigned i = 0; i < size; i++) {
	  ((char *) buffer)[i] = input_getc();
	}
  } else if (fd == 1) {
	/* STDOUT */
	f->eax = -1;
  } else {
	if (!is_valid_fd(fd)) {
	  f->eax = -1;
	  return;
	}

	lock_acquire(&fs_lock);
	struct file *file = get_file_thread(fd);
	f->eax = file_read(file, buffer, size);
	lock_release(&fs_lock);
  }
}

static void sys_write(struct intr_frame *f) {
  int *esp = (int *) f->esp;
  validate_stack(esp, 12);

  int fd = esp[1];
  char *buffer = (char *) esp[2];
  unsigned size = (unsigned) esp[3];

  if (size == 0) {
	f->eax = 0;
	return;
  }

  validate_stack(buffer, 0);
  validate_stack((const uint8_t *)buffer, size);

  if (fd == 0) {\
	/* STDIN */
	f->eax = -1;
  } else if (fd == 1) {
	/* STDOUT */
	putbuf(buffer, size);
    f->eax = size;
  } else {
	if (!is_valid_fd(fd)) {
	  f->eax = -1;
	  return;
	}

	lock_acquire(&fs_lock);
	struct file *file = get_file_thread(fd);
	f->eax = file_write(file, buffer, size);
	lock_release(&fs_lock);
  }
}

static void sys_seek(struct intr_frame *f) {
  int *esp = (int *) f->esp;
  validate_stack(esp, 8);

  int fd = esp[1];
  unsigned position = (unsigned) esp[2];

  if (!is_valid_fd(fd)) return;
  
  lock_acquire(&fs_lock);

  struct file* file= get_file_thread(fd);
  file_seek(file, position);

  lock_release(&fs_lock);
}

static void sys_tell(struct intr_frame *f) {
  int *esp = (int *) f->esp;
  validate_stack(esp, 4);

  int fd = esp[1];
  if (!is_valid_fd(fd)) {
	f->eax = -1;
	return;
  }

  lock_acquire(&fs_lock);

  struct file* file = get_file_thread(fd);
  f->eax = file_tell(file);

  lock_release(&fs_lock);
}

static void sys_close(struct intr_frame *f) {
  int *esp = (int *) f->esp;
  validate_stack(esp, 4);

  int fd = esp[1];
  if (!is_valid_fd(fd)) return;

  lock_acquire(&fs_lock);
  close_file_thread(fd);
  lock_release(&fs_lock);
}


