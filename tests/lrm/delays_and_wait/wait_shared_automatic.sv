// 6.21, 9.3.2, 9.4.3: processes forked in an automatic task share its variables, and
// each activation has its own. The first activation starts at 0 and writes only at
// even times, the second starts at 1 and writes only at odd times.
`timescale 1ns/1ns
module top;
  typedef struct { int x, y; } pair_t;

  task automatic run(string id);
    int a = 0, b = 0;
    string s = "no";
    int q [$];
    pair_t p;

    fork
      #2 a = 1;
    join_none
    wait (a == 1) $display("%s parent waits %0d", id, $time);

    fork
      wait (a == 2) $display("%s child waits %0d", id, $time);
    join_none
    #2 a = 2;

    fork
      wait (a == 3) $display("%s sibling waits %0d", id, $time);
      #2 a = 3;
    join
    fork
      wait (s == "go") $display("%s string %0d", id, $time);
      #2 s = "go";
    join
    fork
      wait (q.size() == 1) $display("%s queue %0d", id, $time);
      #2 q.push_back(1);
    join
    fork
      wait (p.x == 1) $display("%s struct %0d", id, $time);
      #2 p.x = 1;
    join
    fork
      wait (a == 4 && b == 4) $display("%s two variables %0d", id, $time);
      begin
        #2 a = 4;
        #2 b = 4;
      end
    join
  endtask

  initial run("first");
  initial #1 run("second");
endmodule
