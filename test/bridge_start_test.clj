(require '[clojure.test :refer [deftest is run-tests]]
         '[open-beat-control.util :as util]
         '[open-beat-control.osc-server :as server]
         '[beat-carabiner.core :as carabiner])

;; The fake avoids network I/O while exercising the real entry-point code.
(alter-meta! #'util/virtual-cdj dissoc :tag)
(load-file "src/open_beat_control/core.clj")

(definterface FakeVirtualCdj
  (getDeviceNumber [])
  (setSendingStatus [enabled])
  (isSendingStatus [])
  (becomeTempoMaster [])
  (setTempo [tempo])
  (setPlaying [playing])
  (setSynced [synced]))

(deftype TestCdj [events]
  FakeVirtualCdj
  (getDeviceNumber [_] 4)
  (setSendingStatus [_ enabled] (swap! events conj [:sending enabled]))
  (isSendingStatus [_] true)
  (becomeTempoMaster [_] (swap! events conj :master-requested))
  (setTempo [_ tempo] (swap! events conj [:tempo tempo]))
  (setPlaying [_ playing] (swap! events conj [:playing playing]))
  (setSynced [_ synced] (swap! events conj [:synced synced])))

(deftest starts-beats-even-when-master-handoff-is-pending
  (let [events (atom [])
        cdj (TestCdj. events)
        establish (ns-resolve 'open-beat-control.core 'establish-bridge-mode)]
    (with-redefs [util/virtual-cdj cdj
                  carabiner/state (constantly {:link-bpm 120.0})
                  carabiner/set-sync-mode #(swap! events conj [:mode %])]
      (establish true))
    (is (= [:master-requested [:tempo 120.0] [:mode :full] [:playing true]]
           @events))))

(deftest sync-only-still-sends-status-without-starting-track-services
  (let [events (atom [])
        configure (ns-resolve 'open-beat-control.core 'configure-player)
        finders (ns-resolve 'open-beat-control.core 'start-other-finders)]
    (with-redefs-fn {#'util/virtual-cdj (TestCdj. events)
                     #'util/real-player? (constantly true)
                     finders #(swap! events conj :finders)}
      #(configure true))
    (is (= [[:sending true]] @events))))

(def initial-lock (ns-resolve 'open-beat-control.core 'initial-lock))
(def tick! (ns-resolve 'open-beat-control.core 'tick-master!))
(def command (ns-resolve 'open-beat-control.core 'master-command))
(def handle-master (ns-resolve 'open-beat-control.core 'master-handler))
(def sample (ns-resolve 'open-beat-control.core 'master-sample))

(definterface MasterCdj
  (getDeviceNumber [])
  (isRunning [])
  (isSendingStatus [])
  (isTempoMaster [])
  (getTempoMaster []))

(deftype MasterPlayer [id owner]
  MasterCdj
  (getDeviceNumber [_] id)
  (isRunning [_] true)
  (isSendingStatus [_] true)
  (isTempoMaster [_] (= id @owner))
  (getTempoMaster [_] (when (and @owner (not= id @owner))
                        (MasterPlayer. @owner owner))))

(def connected {:running 1 :sync-mode :full :link-peers 2 :link-bpm 128.0})

(deftest distinguish-local-master-from-no-master-and-check-link
  (let [owner (atom 4)
        link (atom connected)]
    (with-redefs [util/virtual-cdj (MasterPlayer. 4 owner)
                  carabiner/state (fn [] @link)]
      (is (= {:pi 4 :owner 4 :ready true} (sample)))
      (reset! owner nil)
      (is (= {:pi 4 :owner 0 :ready true} (sample)))
      (reset! owner 1)
      (is (= {:pi 4 :owner 1 :ready true} (sample)))
      (doseq [unavailable [{:link-peers 0} {:link-bpm nil} {:running nil} {:sync-mode :passive}]]
        (reset! link (merge connected unavailable))
        (is (not (:ready (sample))))))))

(deftest handoff-needs-confirmation-and-retries-are-bounded
  (let [guard (atom (initial-lock true))
        observed (atom {:pi 4 :owner 4 :ready true})
        requests (atom [])]
    (with-redefs-fn {sample (fn [] @observed)
                     #'carabiner/link-master (fn [value] (swap! requests conj value))}
      (fn []
        (tick! guard 0)
        (is (= :held (:phase @guard)))
        (swap! observed assoc :owner 1)
        (tick! guard 100)
        (tick! guard 699)
        (is (= :settling (:phase @guard)))
        (is (empty? @requests))
        (tick! guard 700)
        (tick! guard 2199)
        (is (= [true] @requests))
        (is (= :requesting (:phase @guard)))
        (tick! guard 2200)
        ;; A brief, contradictory report must not restart all three tries.
        (swap! observed assoc :owner 4)
        (tick! guard 2400)
        (swap! observed assoc :owner 1)
        (doseq [t [2600 3700 5200 20000]] (tick! guard t))
        (is (= :failed (:phase @guard)))
        (is (= [true true true] @requests))
        (swap! guard command "reclaim")
        (tick! guard 20100)
        (is (= 4 (count @requests)))
        (swap! observed assoc :owner 4)
        (tick! guard 20200)
        (tick! guard 21200)
        (is (= [:held 0] ((juxt :phase :attempts) @guard)))
        (swap! observed assoc :owner 1)
        (tick! guard 21300)
        (tick! guard 21900)
        (is (= 5 (count @requests)))))))

(deftest unlock-cancels-retries-and-manual-reclaim-stays-manual
  (let [guard (atom (initial-lock true))
        observed (atom {:pi 4 :owner 1 :ready false})
        requests (atom [])]
    (with-redefs-fn {sample (fn [] @observed)
                     #'carabiner/link-master (fn [value] (swap! requests conj value))}
      (fn []
        (tick! guard 0)
        (swap! guard command "reclaim")
        (tick! guard 5000)
        (is (empty? @requests))
        (swap! observed assoc :ready true)
        (tick! guard 5100)
        (tick! guard 5700)
        (swap! guard command "unlock")
        (tick! guard 9000)
        (is (= :free (:phase @guard)))
        (is (= [true] @requests))
        (swap! guard command "reclaim")
        (tick! guard 9100)
        (is (= [true true] @requests))
        (swap! observed assoc :owner 4)
        (tick! guard 9200)
        (swap! observed assoc :owner 1)
        (tick! guard 9300)
        (tick! guard 17000)
        (is (= :free (:phase @guard)))
        (is (false? (:enabled @guard)))
        (is (= [true true] @requests))
        (swap! guard command "lock")
        (tick! guard 17100)
        (swap! observed assoc :ready false)
        (tick! guard 18000)
        (is (= :waiting (:phase @guard)))
        (is (= [true true] @requests))))))

(deftest only-local-known-master-commands
  (let [guard (atom (initial-lock true))
        replies (atom [])
        local {:src-host "localhost" :args ["unlock"]}]
    (with-redefs [server/respond (fn [_ & packet] (swap! replies conj (vec packet)))]
      (handle-master guard (assoc local :src-host "192.168.77.2"))
      (handle-master guard (assoc local :args ["unlock" "extra"]))
      (handle-master guard (assoc local :args ["invalid"]))
      (is (:enabled @guard))
      (is (empty? @replies))
      (handle-master guard local)
      (is (false? (:enabled @guard)))
      (is (= [["/pi/master" 0 0 0 "waiting" 0]] @replies)))))

(let [{:keys [fail error]} (run-tests)]
  (when (pos? (+ fail error))
    (System/exit 1)))
