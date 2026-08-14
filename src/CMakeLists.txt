cmake_minimum_required(VERSION 3.20)
project(FamilyShellWorkspace LANGUAGES CXX)

add_subdirectory(FamilyShell.Core)

# FamilyShell.App (WinUI 3) is maintained as a VS project under FamilyShell.App/.
# Link FamilyShell.Core from that project after the WinUI host is created.
