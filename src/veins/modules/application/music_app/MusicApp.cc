//
// Copyright (C) 2006-2011 Christoph Sommer <christoph.sommer@uibk.ac.at>
//
// Documentation for these modules is at http://veins.car2x.org/
//
// SPDX-License-Identifier: GPL-2.0-or-later
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program; if not, write to the Free Software
// Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
//

#include "veins/modules/application/music_app/MusicApp.h"
#include "veins/modules/application/music_app/MusicAppMessage_m.h"
#include <vector>
#include <string>
#include <fstream>
#include <map>
using namespace veins;

Define_Module(veins::MusicApp);

struct Song {
    std::string name;
    std::string artist;
    std::string genre;
};

struct PlaylistEntry {
    std::string name;
    std::string artist;
    std::string genre;
    int musicScore;
    int vehicleId;
    double receivedTime;
};
struct CommunicationLog {
    int senderID;
    int receiverID;
    std::string songName;
    std::string artist;
    int musicScore;
    double timestamp;
    std::string messageType;
};

void MusicApp::initialize(int stage)
{
    DemoBaseApplLayer::initialize(stage);
    if (stage == 0) {
        sentMessage = false;
        requestedPlaylist = false;
        lastDroveAt = simTime();
        currentSubscribedServiceId = -1;
        lastPlaylistRequesterId = -1;
        waitingForSong = false;
        isRSU = par("myIsRSU").boolValue();
        resendTimer = new cMessage("resendTimer");
        songPool = {
            {"Dudu", "Tarkan", "Pop"},
            {"Istanbul Hatirasi", "Sezen Aksu", "Pop"},
            {"Senden Daha Guzel", "Duman", "Rock"},
            {"Cevapsiz Sorular", "Manga", "Rock"},
            {"Bir Derdim Var", "Mor ve Otesi", "Rock"},
            {"Bohemian Rhapsody", "Queen", "Classic Rock"},
            {"Blinding Lights", "The Weeknd", "Synthpop"},
            {"Shape of You", "Ed Sheeran", "Pop"},
            {"Believer", "Imagine Dragons", "Indie Rock"},
            {"Numb", "Linkin Park", "Nu Metal"}
        };
        collectedPlaylist.clear();
        vehiclesPlaylists.clear();
        sentSongs.clear();
        communicationLog.clear();
    }
}

void MusicApp::onWSA(DemoServiceAdvertisment* wsa)
{
    if (currentSubscribedServiceId == -1) {
        mac->changeServiceChannel(static_cast<Channel>(wsa->getTargetChannel()));
        currentSubscribedServiceId = wsa->getPsid();

        if (currentOfferedServiceId != wsa->getPsid()) {
            stopService();
            startService(static_cast<Channel>(wsa->getTargetChannel()), wsa->getPsid(), "Mirrored Traffic Service");

        }
    }
}

void MusicApp::onWSM(BaseFrame1609_4* frame)
{
    auto* wsm = check_and_cast<MusicAppMessage*>(frame);
    int type = wsm->getMessageType();
    int sender = wsm->getSenderAddress();

    if (sender == myId) return;

    if (isRSU) {
        if (type == SONG) {
            PlaylistEntry e;
            e.name = wsm->getSongName();
            e.artist = wsm->getArtistName();
            e.genre = wsm->getGenre();
            e.musicScore = wsm->getMusicScore();
            e.vehicleId = sender;
            e.receivedTime = simTime().dbl();
            collectedPlaylist.push_back(e);
            vehiclesPlaylists[sender].push_back(e);
            EV << "RSU şarkı aldı: " << e.name << " gönderici: " << sender << endl ;
        }
        else if (type == PLAYLIST_REQUEST) {
            for (const auto& song : collectedPlaylist) {
                auto* reply = new MusicAppMessage();
                populateWSM(reply);
                reply->setMessageType(PLAYLIST_RESPONSE);
                reply->setSenderAddress(myId);
                reply->setSongName(song.name.c_str());
                reply->setArtistName(song.artist.c_str());
                reply->setGenre(song.genre.c_str());
                reply->setMusicScore(song.musicScore);
                sendDown(reply);
            }
            EV << "RSU playlist gönderdi:  " << myId << endl;
        }
        return;
    }
    if (type == SONG ) {
        if (waitingForSong) {
            PlaylistEntry e;
            e.name = wsm->getSongName();
            e.artist = wsm->getArtistName();
            e.genre = wsm->getGenre();
            e.musicScore = wsm->getMusicScore();
            e.vehicleId = sender;
            e.receivedTime = simTime().dbl();
            vehiclesPlaylists[sender].push_back(e);

            findHost()->getDisplayString().setTagArg("i", 1, "green");
            EV << "Araç " << myId << ", araç "<< sender << "tarafından gönderilen şarkıyı aldı: " << e.name << endl;
            waitingForSong = false;
        }
    }
    else if (type == SONG_REQUEST) {
        Song s = songPool[intuniform(0, songPool.size() - 1)];
        auto* reply = new MusicAppMessage();
        populateWSM(reply);
        reply->setMessageType(SONG);
        reply->setSenderAddress(myId);
        reply->setSongName(s.name.c_str());
        reply->setArtistName(s.artist.c_str());
        reply->setGenre(s.genre.c_str());
        int score = intuniform(1, 10);
        reply->setMusicScore(score);
        sendDown(reply);

        PlaylistEntry sent;
        sent.name = s.name;
        sent.artist = s.artist;
        sent.genre = s.genre;
        sent.musicScore = score;
        sent.vehicleId = sender;
        sent.receivedTime = simTime().dbl();
        sentSongs[sender].push_back(sent);

        CommunicationLog log;
        log.senderID = myId;
        log.receiverID = sender;
        log.songName = s.name;
        log.artist = s.artist;
        log.musicScore = score;
        log.timestamp = simTime().dbl();
        log.messageType = "SONG";
        communicationLog.push_back(log);

        EV << "Araç " << sender << ", "<< myId << " aracına şarkı gönderdi: " << s.name << endl;

    }

}

void MusicApp::handleSelfMsg(cMessage* msg)
{
    if (msg == resendTimer) {
        if (!sentMessage && mobility && mobility->getSpeed() < 5) {
            if (!songPool.empty()) {
                int randIdx = intuniform(0, songPool.size() - 1);
                Song selectedSong = songPool[randIdx];
                auto* wsm = new MusicAppMessage();
                populateWSM(wsm);
                wsm->setMessageType(SONG);
                wsm->setSenderAddress(myId);
                wsm->setSongName(selectedSong.name.c_str());
                wsm->setArtistName(selectedSong.artist.c_str());
                wsm->setGenre(selectedSong.genre.c_str());
                wsm->setMusicScore(intuniform(1, 10));
                sendDown(wsm);

                scheduleAt(simTime() + 0.5, resendTimer);
                EV << "Araç " << myId << " şarkıyı tekrar önerdi: " << selectedSong.name << endl ;
            }
        }

    }
    else {
        DemoBaseApplLayer::handleSelfMsg(msg);
    }

}

void MusicApp::handlePositionUpdate(cObject* obj)
{
    DemoBaseApplLayer::handlePositionUpdate(obj);
    if (!mobility) return;
    if (isRSU) return;

    double speed = mobility->getSpeed();

    // === YAVAS HAREKET ===
    if (speed < 5 ) {
        if (!songPool.empty() && !sentMessage) {
            int randIdx = intuniform(0, songPool.size() - 1);
            Song selectedSong = songPool[randIdx];

            auto* wsm = new MusicAppMessage();
            populateWSM(wsm);
            wsm->setMessageType(SONG);
            wsm->setSenderAddress(myId);
            wsm->setSongName(selectedSong.name.c_str());
            wsm->setArtistName(selectedSong.artist.c_str());
            wsm->setGenre(selectedSong.genre.c_str());
            wsm->setMusicScore(intuniform(1, 10));

            sendDown(wsm);
            sentMessage = true;
            if (!resendTimer->isScheduled()) {
               scheduleAt(simTime() + 0.5, resendTimer);
           }

            findHost()->getDisplayString().setTagArg("i", 1, "blue");

            EV << "Araç " << myId << " şarkı yayınladı: " << selectedSong.name << endl;
        }
        if (simTime().dbl() > 0 && ((int)simTime().dbl() % 2 == 0)) {
            auto* req = new MusicAppMessage();
            populateWSM(req);
            req->setMessageType(SONG_REQUEST);
            req->setSenderAddress(myId);
            sendDown(req);
            waitingForSong = true;
            EV << "Araç " << myId << " baska aractan sarki istedi." << endl;
        }
        return;
    }

    // === RESET ===
    if (speed > 10) {
        sentMessage = false;
        requestedPlaylist = false;
        waitingForSong = false;
        findHost()->getDisplayString().setTagArg("i", 1, "");
        if (resendTimer->isScheduled()) {
            cancelEvent(resendTimer);
        }
    }
}

void MusicApp::finish(){
    if (resendTimer != nullptr) {
        if (resendTimer->isScheduled()) {
            cancelEvent(resendTimer);
        }
        delete resendTimer;
        resendTimer = nullptr;
    }
    std::string filename = "playlist_node_" + std::to_string(myId) + ".txt";
    std::ofstream outfile(filename);

    if (outfile.is_open()) {
        outfile << "======================================\n";
        outfile << "Alınan Şarkılar - Araç " << myId << "\n";
        outfile << "======================================\n";
        if (vehiclesPlaylists.empty()){
            outfile << "Henüz şarkı alınmadı.\n";
        } else {
            std::map<int, std::vector<PlaylistEntry>>::iterator it;
            for (it = vehiclesPlaylists.begin(); it != vehiclesPlaylists.end(); ++it) {
                int senderId = it->first;
                const std::vector<PlaylistEntry>& songs = it->second;

                outfile << "\nKaynak Arac ID: " << senderId << "\n";
                int rank=1;
                for (const auto& entry : songs) {
                    outfile << rank << ". " << entry.name << "\n";
                    outfile << "    Sanatci: " << entry.artist << "\n";
                    outfile << "    Tur: " << entry.genre << "\n";
                    outfile << "    Puan: " << entry.musicScore << "/10\n";
                    outfile << "    Alim Zamani: " << entry.receivedTime << "s\n";
                    outfile << "\n";
                    rank++;
                }
            }
        }
        outfile << "======================================\n";
        outfile.close();

        std::string sentFilename = "sent_songs_" + std::to_string(myId) + ".txt";
        std::ofstream sentFile(sentFilename);

        if (sentFile.is_open()) {
            sentFile << "======================================\n";
            sentFile << "Gonderilen Şarkılar - Araç " << myId << "\n";
            sentFile << "======================================\n";
            if (sentSongs.empty()) {
                sentFile << "Henuz sarki gonderilmedi.\n";
            } else {
                std::map<int, std::vector<PlaylistEntry>>::iterator it;
                for (it = sentSongs.begin(); it != sentSongs.end(); ++it) {
                    int receiverId = it->first;
                    const std::vector<PlaylistEntry>& songs = it->second;
                    sentFile << "\nHedef Arac ID: " << receiverId << "\n";
                    int rank = 1;
                    for (const auto& entry : songs) {
                        sentFile << rank << ". " << entry.name << "\n";
                        sentFile << "    Sanatci: " << entry.artist << "\n";
                        sentFile << "    Tur: " << entry.genre << "\n";
                        sentFile << "    Puan: " << entry.musicScore << "/10\n";
                        sentFile << "    Gonderim Zamani: " << entry.receivedTime << "s\n";
                        sentFile << "\n";
                        rank++;
                    }
                }
            }
            sentFile.close();
        }
    }

    if (isRSU) {
       std::ofstream out("rsu_playlist.txt");

       if (out.is_open()) {
           out << "=========== RSU PLAYLIST ===========" << std::endl;
           out << "Toplam sarki: " << collectedPlaylist.size() << std::endl;
           out << "Simulasyon zamani: " << simTime() << " s\n\n";

           int i = 1;
           for (const auto& e : collectedPlaylist) {
               out << i++ << ". " << e.name << "\n";
               out << "   Artist : " << e.artist << "\n";
               out << "   Tur    : " << e.genre << "\n";
               out << "   Puan   : " << e.musicScore << "\n";
               out << "   Gonderen Arac : " << e.vehicleId << "\n";
               out << "   Zaman  : " << e.receivedTime << " s\n\n";
           }

           out << "====================================" << std::endl;
           out.close();
       }

       EV << "[RSU] Playlist dosyaya yazildi: rsu_playlist.txt\n";
   }

    DemoBaseApplLayer::finish();

}
