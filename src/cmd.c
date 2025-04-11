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

#define READ		0
#define WRITE		1

/**
 * Internal change-directory command.
 */
static bool shell_cd(word_t *dir)
{
	/* TODO: Execute cd. */
	char *path = get_word(dir);		// Extract the path from the word_t structure
	int ret = chdir(path);
	if (ret == -1) {				// If chdir fails, print an error message
		fprintf(stderr, "cd: %s: No such file or directory\n", path);
	}
	free(path);
	return ret == 0;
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
        return 0;
	}

	/* TODO: If builtin command, execute the command. */
	char *command = get_word(s->verb); // Get the command

	if (strcmp(command, "exit") == 0 || strcmp(command, "quit") == 0) { // Check if the command is exit or quit
        free(command);
        return shell_exit();
    }

	if (strcmp(command, "cd") == 0) { // Check if the command is cd
        bool success;
        if (s->params) {
            success = shell_cd(s->params);
        } else {
            /* CD without parameters - do nothing */
            success = true;
        }
        free(command);
        return success ? 0 : 1;
    }

	/* TODO: If variable assignment, execute the assignment and return
	 * the exit status.
	 */
	if (strchr(command, '=') != NULL) { // Check if the command is an environment variable assignment
		/* Split the command into variable name and value */
        char *equal_sign = strchr(command, '=');
        *equal_sign = '\0';  // Split the string
        char *value = equal_sign + 1;
        
        /* Set environment variable */
        setenv(command, value, 1);
        free(command);
        return 0;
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

		/* Input redirection (<) */
		if (s->in) { 					// Check if there is input redirection
			/* Open input file */
			char *in_file = get_word(s->in);
			int fd = open(in_file, O_RDONLY);
			if (fd < 0) {				// If open fails, print an error message
				perror("open input");
				exit(EXIT_FAILURE);
			}
			dup2(fd, STDIN_FILENO);
			close(fd);
			free(in_file);
		}

		/* Output redirection (> or >>) */
		if (s->out) { 						// Check if there is output redirection
			/* Open output file */
			char *out_file = get_word(s->out);
			int flags = O_WRONLY | O_CREAT;
			if (s->io_flags & IO_OUT_APPEND) // Check if the output is to be appended
				flags |= O_APPEND;
			else
				flags |= O_TRUNC;
			
			int fd = open(out_file, flags, 0644);
			if (fd < 0) { 					// If open fails, print an error message
				perror("open output");
				exit(EXIT_FAILURE);
			}
			dup2(fd, STDOUT_FILENO);
			close(fd);
			free(out_file);
		}

		/* Error redirection (2> or 2>>) */
		if (s->err) { 						// Check if there is error redirection
			/* Open error file */
			char *err_file = get_word(s->err);
			int flags = O_WRONLY | O_CREAT;
			if (s->io_flags & IO_ERR_APPEND) // Check if the error is to be appended
				flags |= O_APPEND;
			else
				flags |= O_TRUNC;
			
			int fd = open(err_file, flags, 0644);
			if (fd < 0) { 					// If open fails, print an error message
				perror("open error");
				exit(EXIT_FAILURE);
			}
			dup2(fd, STDERR_FILENO);
			close(fd);
			free(err_file);
		}
        
        /* Execute command */
        int argc;
        char **argv = get_argv(s, &argc);
        execvp(argv[0], argv);
        
        /* If execvp returns, there was an error */
        fprintf(stderr, "Execution failed for '%s'\n", argv[0]);
        exit(EXIT_FAILURE);
    } else {
        /* Parent process */
        free(command);
        
        /* Wait for child */
        int status;
        waitpid(pid, &status, 0);
        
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
    if (pid1 < 0) { 		// Fork failed
        perror("fork");
        return false;
    } else if (pid1 == 0) { // Child process for first command
        parse_command(cmd1, level + 1, father);
        exit(EXIT_SUCCESS);
    }
    
    /* Fork second command */
    pid2 = fork();
    if (pid2 < 0) { 		// Fork failed
        perror("fork");
        return false;
    } else if (pid2 == 0) { // Child process for second command
        parse_command(cmd2, level + 1, father);
        exit(EXIT_SUCCESS);
    }
    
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
        perror("fork");
        close(pipefd[0]);
        close(pipefd[1]);
        return false;
    } else if (pid1 == 0) {
        /* Child process for first command */
        close(pipefd[0]);  /* Close read end */
        dup2(pipefd[1], STDOUT_FILENO);
        close(pipefd[1]);
        
        int ret = parse_command(cmd1, level + 1, father);
        exit(ret);
    }
    
    /* Fork second command */
    pid2 = fork();
    if (pid2 < 0) {
        perror("fork");
        close(pipefd[0]);
        close(pipefd[1]);
        return false;
    } else if (pid2 == 0) {
        /* Child process for second command */
        close(pipefd[1]);  /* Close write end */
        dup2(pipefd[0], STDIN_FILENO);
        close(pipefd[0]);
        
        int ret = parse_command(cmd2, level + 1, father);
        exit(ret);
    }
    
    /* Parent process */
    close(pipefd[0]);
    close(pipefd[1]);
    
    /* Wait for both children */
    int status1, status2;
    waitpid(pid1, &status1, 0);
    waitpid(pid2, &status2, 0);
    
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

	if (c->op == OP_NONE) {
		/* TODO: Execute a simple command. */
		return parse_simple(c->scmd, level, c);
	}

	int ret_cmd1, ret_cmd2;

	switch (c->op) {
	case OP_SEQUENTIAL:
		/* TODO: Execute the commands one after the other. */
		ret_cmd1 = parse_command(c->cmd1, level + 1, c);
        ret_cmd2 = parse_command(c->cmd2, level + 1, c);
        return ret_cmd2;  /* Return result of last command */

	case OP_PARALLEL:
		/* TODO: Execute the commands simultaneously. */
		return run_in_parallel(c->cmd1, c->cmd2, level + 1, c);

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
        if (ret_cmd1 == 0)
            return parse_command(c->cmd2, level + 1, c);
        return ret_cmd1;

	case OP_PIPE:
		/* TODO: Redirect the output of the first command to the
		 * input of the second.
		 */
		return run_on_pipe(c->cmd1, c->cmd2, level + 1, c);

	default:
		return SHELL_EXIT;
	}
}