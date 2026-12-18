;; Run only on an isolated test runner. Use OBC's real OSC server and monitor
;; with a fake player. A line on stdin simulates pressing MASTER on player 1.
(require '[open-beat-control.osc-server :as server]
         '[beat-carabiner.core :as carabiner])
(load-file "src/open_beat_control/core.clj")

(let [owner (atom 1)
      sample (ns-resolve 'open-beat-control.core 'master-sample)
      start! (ns-resolve 'open-beat-control.core 'start-master-lock!)]
  (with-redefs-fn {sample (fn [] {:ready true :owner @owner :pi 4})
                   #'carabiner/link-master (fn [take?] (when take? (reset! owner 4)))}
    (fn []
      (server/open-server 17002)
      (start! false)
      (while (read-line) (reset! owner 1)))))
(System/exit 0)
