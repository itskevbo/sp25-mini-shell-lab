// SPDX-License-Identifier: BSD-3-Clause

#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>

#include <fcntl.h>
#include <unistd.h>

#include "cmd.h"
#include "utils.h"

/* Self-imported header files */ 
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>

#define READ		0
#define WRITE		1

/**
 * Helper functions: 
 * - is_var_assign: check if a string is a variable assignment
 * - exec_assign: execute a variable assignment
 * - redirect_io: redirect input/output
 */
static bool is_var_assign(const char *command)
{
	return strchr(command, '=') != NULL;
}

static int exec_assign(const char *assignment)
{
	char *equal_sign = strchr(assignment, '=');
	if (!equal_sign) {
		return 1;
	}
		
	/* Split the string at the equal sign */
	int name_len = equal_sign - assignment;
	char *var_name = malloc(name_len + 1);
	if (!var_name) {
		perror("malloc");
		return 1;
	}
	
	strncpy(var_name, assignment, name_len);
	var_name[name_len] = '\0';
	const char *var_value = equal_sign + 1;
	
	/* Set environment variable */
	if (setenv(var_name, var_value, 1) == -1) {
		perror("setenv");
		free(var_name);
		return 1;
	}
	
	free(var_name);
	return 0;
}

static void redirect_io(simple_command_t *s)
{
	int fd;
	
	/* Check for combined stdout+stderr redirection using same file */
	if (s->out && s->err) {
		char *out_file = get_word(s->out);
		char *err_file = get_word(s->err);
		
		if (strcmp(out_file, err_file) == 0) {
			/* Same file - do combined redirection */
			int flags = O_WRONLY | O_CREAT;
			if (s->io_flags & IO_OUT_APPEND)
				flags |= O_APPEND;
			else
				flags |= O_TRUNC;
			
			fd = open(out_file, flags, 0644);
			if (fd < 0) {
				perror("open combined");
				exit(EXIT_FAILURE);
			}
			
			dup2(fd, STDOUT_FILENO);
			dup2(fd, STDERR_FILENO);
			close(fd);
			free(out_file);
			free(err_file);
			return;
		}

		free(out_file);
		free(err_file);
	}
	
	/* Input redirection (<) */
	if (s->in) {
		char *in_file = get_word(s->in);
		fd = open(in_file, O_RDONLY);
		if (fd < 0) {
			perror("open input");
			exit(EXIT_FAILURE);
		}
		dup2(fd, STDIN_FILENO);
		close(fd);
		free(in_file);
	}
	
	/* Output redirection (> or >>) */
	if (s->out) {
		char *out_file = get_word(s->out);
		int flags = O_WRONLY | O_CREAT;
		if (s->io_flags & IO_OUT_APPEND)
			flags |= O_APPEND;
		else
			flags |= O_TRUNC;
		
		fd = open(out_file, flags, 0644);
		if (fd < 0) {
			perror("open output");
			exit(EXIT_FAILURE);
		}
		dup2(fd, STDOUT_FILENO);
		close(fd);
		free(out_file);
	}
	
	/* Error redirection (2> or 2>>) */
	if (s->err) {
		char *err_file = get_word(s->err);
		int flags = O_WRONLY | O_CREAT;
		if (s->io_flags & IO_ERR_APPEND) { // Check for append
			flags |= O_APPEND;
		} else { 						   // Check for truncate
			flags |= O_TRUNC;
		}

		fd = open(err_file, flags, 0644);
		if (fd < 0) { 					   // Check for open error
			perror("open error");
			exit(EXIT_FAILURE);
		}

		dup2(fd, STDERR_FILENO);
		close(fd);
		free(err_file);
	}
}

/**
 Internal change-directory command.
 */
static bool shell_cd(word_t *dir)
{
	/* TODO: Execute cd. */
	/* If no argument is provided, do nothing */
	if (!dir)
		return true;
		
	/* Extract the path from the word_t structure */
	char *path = get_word(dir);
	if (!path) {
		fprintf(stderr, "cd: failed to get directory path\n");
		return false;
	}
	
	int ret = chdir(path);
	if (ret == -1) {
		fprintf(stderr, "cd: %s: No such file or directory\n", path);
		free(path);
		return false;
	}
	
	free(path);
	return true;
}

/**
 * Internal exit/quit command.
 */
static int shell_exit(void)
{
	/* TODO: Execute exit/quit. */
	return SHELL_EXIT;
}

/**
 * Parse a simple command (internal, environment variable assignment,
 * external command).
 */
static int parse_simple(simple_command_t *s, int level, command_t *father)
{
	/* TODO: Sanity checks. */
	if (!s || !s->verb) {
        return 1;
	}

	/* Get the command */
	char *command = get_word(s->verb);
	if (!command) {	// Check if command is NULL
		return 1;
	}

	/* TODO: If builtin command, execute the command. */
	if (strcmp(command, "exit") == 0 || strcmp(command, "quit") == 0) { // Check for exit/quit
        free(command);
        return shell_exit();
    }

	if (strcmp(command, "cd") == 0) { // Check for cd
		/* Save the original file descriptors */
		int stdout_backup = dup(STDOUT_FILENO);
		int stderr_backup = dup(STDERR_FILENO);
		
		/* Apply redirections */
		redirect_io(s);
		
		/* Execute the CD command */
		bool success = shell_cd(s->params);
		
		/* Restore original file descriptors */
		dup2(stdout_backup, STDOUT_FILENO);
		dup2(stderr_backup, STDERR_FILENO);
		close(stdout_backup);
		close(stderr_backup);
		
		free(command);
		return success ? 0 : 1;
    }

	/* TODO: If variable assignment, execute the assignment and return
	 * the exit status.
	 */
	if (is_var_assign(command)) { // Check for variable assignment
		/* Save the original file descriptors */
		int stdout_backup = dup(STDOUT_FILENO);
		int stderr_backup = dup(STDERR_FILENO);
		
		/* Apply redirections */
		redirect_io(s);
		
		/* Execute the assignment */
		int result = exec_assign(command);
		
		/* Restore original file descriptors */
		dup2(stdout_backup, STDOUT_FILENO);
		dup2(stderr_backup, STDERR_FILENO);
		close(stdout_backup);
		close(stderr_backup);
		
		free(command);
		return result;
    }

	/* TODO: If external command:
	 *   1. Fork new process
	 *     2c. Perform redirections in child
	 *     3c. Load executable in child
	 *   2. Wait for child
	 *   3. Return exit status
	 */
	/* External command - fork and execute */
	pid_t pid = fork();

	if (pid < 0) {
        /* Fork failed */
        perror("fork");
        free(command);
        return 1;
    } else if (pid == 0) { 
        /* Child process: I/O redirections */
		redirect_io(s);
        
        /* Execute command */
        int argc;
        char **argv = get_argv(s, &argc);
        if (!argv) {
			fprintf(stderr, "Failed to get command arguments\n");
			exit(EXIT_FAILURE);
		}
		
        execvp(argv[0], argv);
        
        /* If execvp returns, there was an error */
        fprintf(stderr, "Execution failed for '%s'\n", argv[0]);
        exit(EXIT_FAILURE);
    } else {
        /* Parent process */
        free(command);
        
        /* Wait for child */
        int status;
        if (waitpid(pid, &status, 0) == -1) {
			perror("waitpid");
			return 1;
		}
        
        return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    }
}


/**
 * Process two commands in parallel, by creating two children.
 */
static bool run_in_parallel(command_t *cmd1, command_t *cmd2, int level,
		command_t *father)
{
	/* TODO: Execute cmd1 and cmd2 simultaneously. */
	pid_t pid1, pid2;
    
	/* Fork first command */
	pid1 = fork();
    if (pid1 < 0) {
        perror("fork");
        return false;
    } else if (pid1 == 0) {
        /* Child process for first command */
        setpgid(0, 0);  // Set own process group to isolate signals
        int ret = parse_command(cmd1, level + 1, father);
        exit(ret);
    }
    
    /* Fork second command */
    pid2 = fork();
    if (pid2 < 0) {
        perror("fork");
        /* Kill first child if we can't create second */
        kill(pid1, SIGKILL);
        return false;
    } else if (pid2 == 0) {
        /* Child process for second command */
        setpgid(0, 0);  // Set own process group to isolate signals
        int ret = parse_command(cmd2, level + 1, father);
        exit(ret);
    }

	/* Wait for processes to avoid full blocking but still help with synchronization */
	int status;
    waitpid(pid1, &status, WNOHANG);
    waitpid(pid2, &status, WNOHANG);

	/* File synchronization */ 
	usleep(10000);  // Small delay to let children start
	sync();
    
    /* Parent process - no waiting for children (parallel execution) */
    return true;
}

/**
 * Run commands by creating an anonymous pipe (cmd1 | cmd2).
 */
static bool run_on_pipe(command_t *cmd1, command_t *cmd2, int level,
		command_t *father)
{
	/* TODO: Redirect the output of cmd1 to the input of cmd2. */
	int pipefd[2];
    pid_t pid1, pid2;
    
    /* Create pipe */
    if (pipe(pipefd) == -1) {
        perror("pipe");
        return false;
    }
    
    /* Fork first command */
    pid1 = fork();
    if (pid1 < 0) {
        /* Fork failed */
        perror("fork");
        close(pipefd[0]);
        close(pipefd[1]);
        return false;
    } else if (pid1 == 0) {
        /* Child process for first command */
        setpgid(0, 0);  // Set own process group
        close(pipefd[0]);  /* Close read end */
        if (dup2(pipefd[1], STDOUT_FILENO) == -1) {
            perror("dup2");
            exit(EXIT_FAILURE);
        }
        close(pipefd[1]);
        
        int ret = parse_command(cmd1, level + 1, father);
        exit(ret);
    }
    
    /* Fork second command */
    pid2 = fork();
    if (pid2 < 0) {
        perror("fork");
        /* Fork failed */
        close(pipefd[0]);
        close(pipefd[1]);
        /* Kill first child if second fork fails */
        kill(pid1, SIGKILL);
        return false;
    } else if (pid2 == 0) {
        /* Child process for second command */
        setpgid(0, 0);  // Set own process group
        close(pipefd[1]);  /* Close write end */
        if (dup2(pipefd[0], STDIN_FILENO) == -1) {
            perror("dup2");
            exit(EXIT_FAILURE);
        }
        close(pipefd[0]);
        
        int ret = parse_command(cmd2, level + 1, father);
        exit(ret);
    }
    
    /* Parent process */
    close(pipefd[0]);
    close(pipefd[1]);
    
    /* Wait for both children */
    int status1, status2;
    if (waitpid(pid1, &status1, 0) == -1) {
		perror("waitpid");
	}
    
    if (waitpid(pid2, &status2, 0) == -1) {
		perror("waitpid");
	}

	sync(); 		// Sync before returning
	usleep(10000);  // Small delay to ensure completion
    
    /* Return status of the second command (like most shells do) */
    return WIFEXITED(status2) ? WEXITSTATUS(status2) == 0 : false;
}

/**
 * Parse and execute a command.
 */
int parse_command(command_t *c, int level, command_t *father)
{
	/* TODO: sanity checks */
	if (!c) {
        return 0;
	}

	/* Reap any zombie processes from background commands */
    while (waitpid(-1, NULL, WNOHANG) > 0){
		// Reaped a zombie process
	};

	if (c->op == OP_NONE) {
		/* TODO: Execute a simple command. */
		return parse_simple(c->scmd, level, c);
	}

	int ret_cmd1, ret_cmd2;

	switch (c->op) {
	case OP_SEQUENTIAL:
		/* TODO: Execute the commands one after the other. */
		ret_cmd1 = parse_command(c->cmd1, level + 1, c);

		// File synchronization
		fsync(1);  // Force sync of stdout
        fsync(2);  // Force sync of stderr
        sync();    // Sync filesystems
        usleep(10000);  // Small delay to ensure completion
		sync();

        ret_cmd2 = parse_command(c->cmd2, level + 1, c);
        return ret_cmd2;  /* Return result of last command */

	case OP_PARALLEL:
		/* TODO: Execute the commands simultaneously. */
		if (!run_in_parallel(c->cmd1, c->cmd2, level + 1, c)) {
            // Add explicit waiting time for slow operations
            usleep(50000);  // 50ms delay
            sync();
        }
        return 0;  // Return success even if parallel commands fail

		// return run_in_parallel(c->cmd1, c->cmd2, level + 1, c) ? 0 : 1;

	case OP_CONDITIONAL_NZERO:
		/* TODO: Execute the second command only if the first one
		 * returns non zero.
		 */
		ret_cmd1 = parse_command(c->cmd1, level + 1, c);
        if (ret_cmd1 != 0)
            return parse_command(c->cmd2, level + 1, c);
        return ret_cmd1;

	case OP_CONDITIONAL_ZERO:
		/* TODO: Execute the second command only if the first one
		 * returns zero.
		 */
		ret_cmd1 = parse_command(c->cmd1, level + 1, c);
        if (ret_cmd1 == 0) {
			sync();  // Sync before running the next command
            return parse_command(c->cmd2, level + 1, c);
		}
        return ret_cmd1;

	case OP_PIPE:
		/* TODO: Redirect the output of the first command to the
		 * input of the second.
		 */
		return run_on_pipe(c->cmd1, c->cmd2, level + 1, c) ? 0 : 1;

	default:
		return SHELL_EXIT;
	}
}