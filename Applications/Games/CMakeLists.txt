# All games in one program. The argument says which one.
add_executable(Games
    Cards.cpp
    Common.cpp
    FreeCell.cpp
    FreeCellGame.cpp
    Hearts.cpp
    HeartsGame.cpp
    Mahjong.cpp
    MahjongGame.cpp
    Main.cpp
    MineField.cpp
    Minesweeper.cpp
    Solitaire.cpp
    SolitaireGame.cpp
    Spider.cpp
    SpiderGame.cpp)
set_target_properties(Games PROPERTIES AUTOMOC ON)
target_link_libraries(Games PRIVATE LibVitreShell LibVitreQtTheme Qt6::Widgets)
install(TARGETS Games RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/Vitre32")
foreach(name Minesweeper Solitaire FreeCell Spider Hearts Mahjong PurblePlace ChessTitans)
    vitre_add_desktop_entry(${name} Games)
endforeach()
