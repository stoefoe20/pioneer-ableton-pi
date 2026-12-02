(load-file (str (.getParent (java.io.File. *file*)) "/core.clj"))
(apply (resolve 'open-beat-control.core/-main) *command-line-args*)
