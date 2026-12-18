(require '[clojure.test :refer [deftest is run-tests]]
         '[open-beat-control.util :as util]
         '[beat-carabiner.core :as carabiner])

;; The fake avoids network I/O while exercising the real entry-point code.
(alter-meta! #'util/virtual-cdj dissoc :tag)
(load-file "src/open_beat_control/core.clj")

(definterface FakeVirtualCdj
  (isSendingStatus [])
  (becomeTempoMaster [])
  (setTempo [tempo])
  (setPlaying [playing])
  (setSynced [synced]))

(deftype TestCdj [events]
  FakeVirtualCdj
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

(let [{:keys [fail error]} (run-tests)]
  (when (pos? (+ fail error))
    (System/exit 1)))
