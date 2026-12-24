// 16.12.21, 40.5.2: an attempt that is undecided when its clock stops has reached
// no conclusion, so $finish runs neither its pass nor its fail statement. The
// strong operators, whose value would be false, must not print "failed" either.
module top;
  bit clk, start, a, b, c, stopped;
  int n_next, n_next_2, n_always_range, n_eventually;
  int n_eventually_range, n_until, n_until_with, n_strong;

  cover property (@(posedge clk) start and (s_nexttime a))
    if (stopped) $display("s_nexttime covered"); else n_next++;
  cover property (@(posedge clk) start and (s_nexttime [2] a))
    if (stopped) $display("s_nexttime [2] covered"); else n_next_2++;
  cover property (@(posedge clk) start and (s_always [0:3] a))
    if (stopped) $display("s_always [0:3] covered"); else n_always_range++;
  cover property (@(posedge clk) start and (s_eventually c))
    if (stopped) $display("s_eventually covered"); else n_eventually++;
  cover property (@(posedge clk) start and (s_eventually [1:2] c))
    if (stopped) $display("s_eventually [1:2] covered"); else n_eventually_range++;
  cover property (@(posedge clk) start and (a s_until b))
    if (stopped) $display("s_until covered"); else n_until++;
  cover property (@(posedge clk) start and (a s_until_with b))
    if (stopped) $display("s_until_with covered"); else n_until_with++;
  cover property (@(posedge clk) start and strong(a ##1 b))
    if (stopped) $display("strong covered"); else n_strong++;

  assert property (@(posedge clk) start |-> s_nexttime a)
    else $display("s_nexttime failed");
  assert property (@(posedge clk) start |-> s_nexttime [2] a)
    else $display("s_nexttime [2] failed");
  assert property (@(posedge clk) start |-> s_always [0:3] a)
    else $display("s_always [0:3] failed");
  assert property (@(posedge clk) start |-> s_eventually c)
    else $display("s_eventually failed");
  assert property (@(posedge clk) start |-> s_eventually [1:2] c)
    else $display("s_eventually [1:2] failed");
  assert property (@(posedge clk) start |-> a s_until b)
    else $display("s_until failed");
  assert property (@(posedge clk) start |-> a s_until_with b)
    else $display("s_until_with failed");
  assert property (@(posedge clk) start |-> strong(a ##1 b))
    else $display("strong failed");

  initial begin
    // Attempts that succeed, to show that the pass statements run.
    a = 1;
    for (int i = 0; i < 4; i++) begin
      start = (i == 0);
      b = (i == 1);
      c = (i == 1);
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("s_nexttime=%0d s_nexttime[2]=%0d s_always[0:3]=%0d s_eventually=%0d",
             n_next, n_next_2, n_always_range, n_eventually);
    $display("s_eventually[1:2]=%0d s_until=%0d s_until_with=%0d strong=%0d",
             n_eventually_range, n_until, n_until_with, n_strong);
    // Attempts that are undecided when the clock stops.
    start = 1;
    #5 clk = 1;
    #5 clk = 0;
    stopped = 1;
    $display("clock stopped");
    #100 $finish;
  end
endmodule
