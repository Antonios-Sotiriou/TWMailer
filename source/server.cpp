#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include "../headers/ldap_authentication.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <signal.h>
#include <string>
#include <thread>
#include <mutex>
#include "../headers/general_funcs.h"
#include <filesystem>

#ifndef CURRENT_DIR
#define CURRENT_DIR ""
#endif

#define BUF 1024

int abortRequested = 0;
int create_socket = -1;
int new_socket = -1;

std::mutex cout_mutex;
std::mutex spool_mutex;

void clientCommunication(int current_socket, std::string mail_spool_directory);
void signalHandler(int sig);

int main(int argc, char **argv)
{
    socklen_t addrlen;
    struct sockaddr_in address, cliaddress;
    int reuseValue = 1;
    char *mail_spool_dir;

    if (argc < 3 || argc > 3)
    {
        fprintf(stderr, "Wrong arguments are provided. Please use following syntax: \n");
        fprintf(stderr, "./twmailer-server <port> <mail-spool-directoryname>\n");
        return EXIT_FAILURE;
    }

    // Create the mail Spool directory if its not exist.
    namespace fs = std::filesystem;
    std::string new_dir = std::string(CURRENT_DIR) + "/" + argv[2];
    if (!fs::exists(new_dir)) // Check if user folder exists and if not create it.
    {
        if (!fs::create_directory(new_dir))
        {
            fprintf(stdout, "Create user directory failed!\n");
        }
    }

    // SIGNAL HANDLER
    if (signal(SIGINT, signalHandler) == SIG_ERR)
    {
        fprintf(stderr, "signal can not be registered\n");
        return EXIT_FAILURE;
    }

    // CREATE A SOCKET
    if ((create_socket = socket(AF_INET, SOCK_STREAM, 0)) == -1)
    {
        fprintf(stderr, "Socket error\n"); // errno set by socket()
        return EXIT_FAILURE;
    }

    // SET SOCKET OPTIONS
    if (setsockopt(create_socket, SOL_SOCKET, SO_REUSEADDR, &reuseValue, sizeof(reuseValue)) == -1)
    {
        fprintf(stderr, "set socket options - reuseAddr\n");
        return EXIT_FAILURE;
    }

    if (setsockopt(create_socket, SOL_SOCKET, SO_REUSEPORT, &reuseValue, sizeof(reuseValue)) == -1)
    {
        fprintf(stderr, "set socket options - reusePort\n");
        return EXIT_FAILURE;
    }

    // INIT ADDRESS
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = INADDR_ANY;
    address.sin_port = htons(atoi(argv[1]));
    mail_spool_dir = strdup(argv[2]); // Aquire the mail-spool-directory name received from user console arguments.

    // ASSIGN AN ADDRESS WITH PORT TO SOCKET
    if (bind(create_socket, (struct sockaddr *)&address, sizeof(address)) == -1)
    {
        fprintf(stderr, "bind error\n");
        free(mail_spool_dir);
        return EXIT_FAILURE;
    }

    // ALLOW CONNECTION ESTABLISHING
    if (listen(create_socket, 5) == -1)
    {
        fprintf(stderr, "listen error\n");
        free(mail_spool_dir);
        return EXIT_FAILURE;
    }

    while (!abortRequested)
    {
        printf("Waiting for connections...\n");

        // ACCEPTS CONNECTION SETUP
        addrlen = sizeof(struct sockaddr_in);
        if ((new_socket = accept(create_socket, (struct sockaddr *)&cliaddress, &addrlen)) == -1)
        {
            if (abortRequested)
            {
                fprintf(stderr, "accept error after aborted\n");
            }
            else
            {
                fprintf(stderr, "accept error\n");
            }
            break;
        }

        // START CLIENT. Probably here we should implement fork or threads.
        cout_mutex.lock();
        fprintf(stdout, "Client connected from %s:%d...\n", inet_ntoa(cliaddress.sin_addr), ntohs(cliaddress.sin_port));
        cout_mutex.unlock();
        std::thread th(clientCommunication, new_socket, std::string(argv[2]));
        th.detach();

        new_socket = -1;
    }

    // frees the descriptor
    if (create_socket != -1)
    {
        if (shutdown(create_socket, SHUT_RDWR) == -1)
        {
            fprintf(stderr, "shutdown create_socket\n");
        }
        if (close(create_socket) == -1)
        {
            fprintf(stderr, "close create_socket\n");
        }
    }

    free(mail_spool_dir);

    return EXIT_SUCCESS;
}
void clientCommunication(int current_socket, std::string mail_spool_directory)
{
    char buffer[BUF];
    int size;

    // Serverseitige Session
    // speichert den angemeldeten Benutzer und den Login-Status dieser Verbindung
    std::string logged_in_user;
    bool authenticated = false;

    // SEND welcome message
    strcpy(buffer, "Connected to Server!\r\n");
    if (send(current_socket, buffer, strlen(buffer), 0) == -1)
    {
        shutdown(current_socket, SHUT_RDWR);
        close(current_socket);
        return;
    }

    while (1)
    {
        // RECEIVE
        std::string received_data;
        bool request_complete = false;

        while (!request_complete)
        {
            size = recv(current_socket, buffer, BUF - 1, 0);

            if (size == -1)
            {
                if (abortRequested)
                {
                    cout_mutex.lock();
                    fprintf(stderr, "recv error after aborted\n");
                    cout_mutex.unlock();
                }
                else
                {
                    cout_mutex.lock();
                    fprintf(stderr, "recv error\n");
                    cout_mutex.unlock();
                }
                break;
            }
            else if (size == 0)
            {
                cout_mutex.lock();
                fprintf(stdout, "Client closed remote socket\n");
                cout_mutex.unlock();
                break;
            }

            buffer[size] = '\0';
            received_data += buffer;

            if (received_data == "quit")
            {
                request_complete = true;
                break;
            }

            if (abortRequested)
                break;

            std::size_t command_end = received_data.find('\n');

            if (command_end < received_data.length())
            {
                std::string method = received_data.substr(0, command_end);

                if (method == "SEND")
                {
                    if (received_data.size() >= 2 &&
                        received_data.substr(received_data.length() - 2) == ".\n")
                    {
                        request_complete = true;
                    }
                }
                else
                {
                    int expected = 1;

                    if (method == "LOGIN")
                        expected = 3;
                    else if (method == "READ" || method == "DEL")
                        expected = 2;

                    int actual = 0;

                    for (char character : received_data)
                    {
                        if (character == '\n')
                            actual++;
                    }

                    if (actual >= expected)
                        request_complete = true;
                }
            }
        }

        if (!request_complete)
            break;

        if (received_data == "quit" || abortRequested)
            break;

        std::string response;
        // Verarbeitet den LOGIN-Befehl auf der Serverseite
        if (received_data.rfind("LOGIN\n", 0) == 0)
        {
            std::string login_data = received_data.substr(6);

            std::size_t username_end = login_data.find('\n');

            if (username_end != std::string::npos)
            {
                std::size_t password_end = login_data.find('\n', username_end + 1);

                if (password_end != std::string::npos)
                {
                    std::string username = login_data.substr(0, username_end);
                    std::string password = login_data.substr(
                        username_end + 1,
                        password_end - username_end - 1);

                    if (isValidUsername(username) && authenticateLdap(username, password))
                    {
                        logged_in_user = username;
                        authenticated = true;
                        response = "OK\n";
                    }
                    else
                    {
                        response = "ERR\n";
                    }
                }
                else
                {
                    response = "ERR\n";
                }
            }
            else
            {
                response = "ERR\n";
            }
        }
        else if (!authenticated) // Nur angemeldete Benutzer duerfen Befehle ausfuehren
        {

            response = "ERR\n";
        }
        else
        {
            spool_mutex.lock();

            if (dispatchUserRequest(received_data, mail_spool_directory, logged_in_user, response) == -1)
            {
                response = "ERR\n";
            }

            spool_mutex.unlock();
        }

        memset(&buffer, 0, BUF); // reset received_data for the next command.

        std::size_t total_sent = 0;
        std::size_t expected = response.length();

        while (total_sent < expected)
        {
            ssize_t sent_size = send(
                current_socket,
                response.c_str() + total_sent,
                expected - total_sent,
                0);

            if (sent_size <= 0)
            {
                perror("send error");
                break;
            }

            total_sent += static_cast<std::size_t>(sent_size);
        }

        if (total_sent < expected)
        {
            break;
        }
    }

    // closes/frees the descriptor if not already
    if (current_socket != -1)
    {
        if (shutdown(current_socket, SHUT_RDWR) == -1)
        {
            cout_mutex.lock();
            fprintf(stderr, "shutdown new_socket\n");
            cout_mutex.unlock();
        }
        if (close(current_socket) == -1)
        {
            cout_mutex.lock();
            fprintf(stderr, "close new_socket\n");
            cout_mutex.unlock();
        }
    }
}
void signalHandler(int sig)
{
    if (sig == SIGINT)
    {
        printf("abort Requested... \n"); // ignore error
        abortRequested = 1;

        // With shutdown() one can initiate normal TCP close sequence ignoring the reference count.
        if (new_socket != -1)
        {
            if (shutdown(new_socket, SHUT_RDWR) == -1)
            {
                perror("shutdown new_socket\n");
            }
            if (close(new_socket) == -1)
            {
                perror("close new_socket\n");
            }
            new_socket = -1;
        }

        if (create_socket != -1)
        {
            if (shutdown(create_socket, SHUT_RDWR) == -1)
            {
                perror("shutdown create_socket\n");
            }
            if (close(create_socket) == -1)
            {
                perror("close create_socket\n");
            }
            create_socket = -1;
        }
    }
    else
    {
        exit(sig);
    }
}
