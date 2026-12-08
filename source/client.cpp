#include <iostream>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include "../headers/get_user_pswd.h"
#include "../headers/ldap_authentication.h"
#include "../headers/general_funcs.h"

#ifndef CURRENT_DIR
#define CURRENT_DIR ""
#endif

#include <filesystem>

#define BUF 1024

static void send(std::string &outgoing);
static void list(std::string &outgoing);
static void read(std::string &outgoing);
static void del(std::string &outgoing);
static bool login(std::string &user, int current_socket);

int main(int argc, char **argv)
{
    char buffer[BUF];
    struct sockaddr_in address;
    int create_socket = 0, size = 0;
    std::string user;
    bool user_logged_in = false;

    if (argc < 3 || argc > 3)
    {
        fprintf(stdout, "Wrong arguments are provided. Please use following syntax: \n");
        fprintf(stderr, "./twmailer-client <ip> <port>\n");
        return EXIT_FAILURE;
    }

    // CREATE A SOCKET
    if ((create_socket = socket(AF_INET, SOCK_STREAM, 0)) == -1)
    {
        perror("Socket error");
        return EXIT_FAILURE;
    }

    // INIT ADDRESS
    memset(&address, 0, sizeof(address)); // init storage with 0
    address.sin_family = AF_INET;         // IPv4

    inet_aton(argv[1], &address.sin_addr);
    address.sin_port = htons(atoi(argv[2])); // Assign the port received from user console arguments to the socket.

    // CREATE A CONNECTION
    if (connect(create_socket, (struct sockaddr *)&address, sizeof(address)) == -1)
    {
        perror("Connect error - no server available");
        return EXIT_FAILURE;
    }

    // Connection with server established
    // RECEIVE DATA
    size = recv(create_socket, buffer, BUF - 1, 0);
    if (size == -1)
    {
        perror("recv error");
    }
    else if (size == 0)
    {
        printf("Server closed remote socket\n"); // ignore error
    }
    else
    {
        buffer[size] = '\0';
        printf("%s", buffer); // ignore error
    }

    int running = 1;
    while (running)
    {
        printf("commands (LOGIN, QUIT, CLEAR) ");
        if (fgets(buffer, BUF - 1, stdin) != NULL)
        {
            if (strncmp(buffer, "QUIT", 4) == 0)
            {
                break;
            }
            else if (strncmp(buffer, "CLEAR", 5) == 0)
            {
                int clear_result = system("clear");
                (void)clear_result;
                continue;
            }
            else if (strncmp(buffer, "LOGIN", 5) == 0)
            {
                if (!user_logged_in)
                {
                    user_logged_in = login(user, create_socket);
                    // user_logged_in = true;
                    if (!user_logged_in)
                    {
                        printf("User login failed!\n");
                        continue;
                    }
                }
            }
            else
            {
                continue;
            }

            if (user_logged_in)
            {
                while (1)
                {
                    printf("commands (SEND, LIST, READ, DEL, CLEAR, LOGOUT, QUIT) ");
                    std::string outgoing; // Stores the complete request before sending it.
                    
                    if (fgets(buffer, BUF - 1, stdin) != NULL)
                    {
                        // SEND DATA
                        

                        if (strncmp(buffer, "QUIT", 4) == 0)
                        {
                            running = 0;
                            break;
                        }
                        else if (strncmp(buffer, "CLEAR", 5) == 0)
                        {
                            int clear_result = system("clear");
                            (void)clear_result;
                            continue;
                        }
                        else if (strncmp(buffer, "LOGOUT", 6) == 0)
                        {
                            user_logged_in = false;
                            break;
                        }
                        else if (strcmp(buffer, "LIST\n") == 0)
                        {
                            list(outgoing);
                        }
                        else if (strcmp(buffer, "READ\n") == 0)
                        {
                            read(outgoing);
                        }
                        else if (strcmp(buffer, "SEND\n") == 0)
                        {
                            send(outgoing);
                        }
                        else if (strcmp(buffer, "DEL\n") == 0)
                        {
                            del(outgoing);
                        }
                        else
                        {
                            outgoing = buffer;
                        }

                        // Send the complete request to the server.
                        std::size_t total_sent = 0;
                        std::size_t expected = outgoing.length();

                        while (total_sent < expected)
                        {
                            ssize_t sent_size = send(
                                create_socket,
                                outgoing.c_str() + total_sent,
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

                    // RECEIVE FEEDBACK. This function blocks until it receives a response from the server.
                    // RECEIVE FEEDBACK
                    std::string response;
                    std::string method = outgoing.substr(0, outgoing.find('\n'));
                    bool response_complete = false;

                    while (!response_complete)
                    {
                        size = recv(create_socket, buffer, BUF - 1, 0);

                        if (size == -1)
                        {
                            perror("recv error");
                            break;
                        }
                        else if (size == 0)
                        {
                            printf("Server closed remote socket\n");
                            break;
                        }

                        buffer[size] = '\0';
                        response += buffer;

                        if (response == "ERR\n")
                            response_complete = true;

                        else if (method == "READ")
                        {
                            if (response.size() >= 2 &&
                                response.substr(response.length() - 2) == ".\n")
                                response_complete = true;
                        }
                        else if (method == "LIST")
                        {
                            std::size_t header_end = response.find('\n');

                            if (header_end < response.length())
                            {
                                std::string header = response.substr(0, header_end);
                                int expected = 1;

                                if (header.find("Total messages: ") == 0)
                                    expected = atoi(header.substr(16).c_str()) + 1;

                                int actual = 0;

                                for (char character : response)
                                {
                                    if (character == '\n')
                                        actual++;
                                }

                                if (actual >= expected)
                                    response_complete = true;
                            }
                        }
                        else
                        {
                            if (response == "OK\n")
                                response_complete = true;
                        }
                    }

                    if (!response_complete)
                        break;

                    printf("%s\n", response.c_str());
                }
            }
        }
    }

    // CLOSES THE DESCRIPTOR
    if (create_socket != -1)
    {
        if (shutdown(create_socket, SHUT_RDWR) == -1)
        {
            // invalid in case the server is gone already
            perror("shutdown create_socket");
        }
        if (close(create_socket) == -1)
        {
            perror("close create_socket");
        }
        create_socket = -1;
    }

    return EXIT_SUCCESS;
}
static void send(std::string &outgoing)
{
    outgoing = "SEND\n"; // Add the SEND command to the request.

    char line[BUF]; // Temporary buffer for reading user input.

    printf("Receiver: ");
    if (fgets(line, BUF, stdin) == NULL)
        return;
    outgoing += line; // Add the receiver to the request.

    printf("Subject: ");
    if (fgets(line, BUF, stdin) == NULL)
        return;
    outgoing += line; // Add the subject to the request.

    printf("Message (finish with a dot on a separate line):\n");

    // Read message lines until the user enters a dot.
    while (fgets(line, BUF, stdin) != NULL)
    {
        outgoing += line; // Add the current message line.

        if (strcmp(line, ".\n") == 0 || strcmp(line, ".") == 0)
        {
            break; // Stop reading when the end marker is entered.
        }
    }
}
static void del(std::string &outgoing)
{
    outgoing = "DEL\n"; // Add the DEL command to the request.

    char line[BUF]; // Temporary buffer for reading user input.

    printf("Message-Number: ");
    if (fgets(line, BUF, stdin) == NULL)
        return;
    outgoing += line; // Add the message number to the request.
}
static void list(std::string &outgoing)
{
    outgoing = "LIST\n";
}
static void read(std::string &outgoing)
{
    outgoing = "READ\n";

    char line[BUF];

    printf("Message number: ");
    if (fgets(line, BUF, stdin) == NULL)
        return;

    outgoing += line;
}
static bool login(std::string &user, int current_socket)
{

    printf("User (max 8 chars): ");
    std::cin >> user;
    std::cin.get(); // Clears the new line char left in stdin

    if (isValidUsername(user))
    {
        std::string password = getpass();

        std::string request = "LOGIN\n" + user + "\n" + password + "\n"; // Sendet die Login-Daten an den Server

        std::size_t total_sent = 0;
        std::size_t expected = request.length();

        while (total_sent < expected)
        {
            ssize_t sent_size = send(
                current_socket,
                request.c_str() + total_sent,
                expected - total_sent,
                0);

            if (sent_size <= 0)
            {
                perror("Login send error");
                return false;
            }

            total_sent += static_cast<std::size_t>(sent_size);
        }

        char response[BUF];
        std::string received_response;
        bool response_complete = false;

        while (!response_complete)
        {
            int size = recv(current_socket, response, BUF - 1, 0);

            if (size <= 0)
            {
                return false;
            }

            response[size] = '\0';
            received_response += response;

            if (received_response == "OK\n" || received_response == "ERR\n")
            {
                response_complete = true;
            }
        }

        return received_response == "OK\n";
    }

    printf("Invalid Username!\n");
    return false;
}
