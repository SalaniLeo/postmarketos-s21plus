# phone: uistim.sh -> move Big Picture focus Right/Left for ~14 s (XTest, no Enter) while uibench runs
( for i in $(seq 14); do python3 /home/user/gamebench/x0-input.py key Right; sleep 0.5; python3 /home/user/gamebench/x0-input.py key Left; sleep 0.5; done ) &
sh /home/user/gamebench/uibench.sh; wait
