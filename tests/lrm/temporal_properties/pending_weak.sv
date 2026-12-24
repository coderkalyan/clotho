// 16.12.21, 40.5.2: an attempt that is undecided when its clock stops has reached
// no conclusion, so $finish runs neither its pass nor its fail statement. The
// weak operators, whose value would be true, must not print "passed" either.
module top;
  bit clk, start, a, b, stopped;
  int f_next, f_next_2, f_always, f_always_range;
  int f_until, f_until_with, f_eventually, f_weak;

  assert property (@(posedge clk) start |-> nexttime a)
    begin if (stopped) $display("nexttime passed"); end
    else if (stopped) $display("nexttime failed"); else f_next++;
  assert property (@(posedge clk) start |-> nexttime [2] a)
    begin if (stopped) $display("nexttime [2] passed"); end
    else if (stopped) $display("nexttime [2] failed"); else f_next_2++;
  assert property (@(posedge clk) start |-> always a)
    begin if (stopped) $display("always passed"); end
    else if (stopped) $display("always failed"); else f_always++;
  assert property (@(posedge clk) start |-> always [0:3] a)
    begin if (stopped) $display("always [0:3] passed"); end
    else if (stopped) $display("always [0:3] failed"); else f_always_range++;
  assert property (@(posedge clk) start |-> a until b)
    begin if (stopped) $display("until passed"); end
    else if (stopped) $display("until failed"); else f_until++;
  assert property (@(posedge clk) start |-> a until_with b)
    begin if (stopped) $display("until_with passed"); end
    else if (stopped) $display("until_with failed"); else f_until_with++;
  assert property (@(posedge clk) start |-> eventually [1:2] a)
    begin if (stopped) $display("eventually [1:2] passed"); end
    else if (stopped) $display("eventually [1:2] failed"); else f_eventually++;
  assert property (@(posedge clk) start |-> weak(a ##1 b))
    begin if (stopped) $display("weak passed"); end
    else if (stopped) $display("weak failed"); else f_weak++;

  initial begin
    // Attempts that fail, to show that the fail statements run.
    for (int i = 0; i < 4; i++) begin
      start = (i == 0);
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("nexttime=%0d nexttime[2]=%0d always=%0d always[0:3]=%0d",
             f_next, f_next_2, f_always, f_always_range);
    $display("until=%0d until_with=%0d eventually[1:2]=%0d weak=%0d",
             f_until, f_until_with, f_eventually, f_weak);
    // Attempts that are undecided when the clock stops.
    start = 1;
    a = 1;
    #5 clk = 1;
    #5 clk = 0;
    stopped = 1;
    $display("clock stopped");
    #100 $finish;
  end
endmodule
