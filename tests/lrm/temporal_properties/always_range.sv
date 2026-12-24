// 16.12.11: always[2:4] p and s_always[2:4] p require p at the second to the
// fourth tick after the starting one, bounds included, and nowhere else.
module top;
  bit clk, start, a;
  int pass_weak, fail_weak, pass_strong, fail_strong;

  assert property (@(posedge clk) start |-> always [2:4] a) else fail_weak++;
  cover property (@(posedge clk) start and (always [2:4] a)) pass_weak++;
  assert property (@(posedge clk) start |-> s_always [2:4] a) else fail_strong++;
  cover property (@(posedge clk) start and (s_always [2:4] a)) pass_strong++;

  // Leftmost bit first, one bit per tick. The attempt starts at the first.
  task run(string what, bit [0:7] a_trace);
    pass_weak = 0;
    fail_weak = 0;
    pass_strong = 0;
    fail_strong = 0;
    for (int i = 0; i < 8; i++) begin
      start = (i == 0);
      a = a_trace[i];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("%s, always: pass=%0d fail=%0d", what, pass_weak, fail_weak);
    $display("%s, s_always: pass=%0d fail=%0d", what, pass_strong, fail_strong);
  endtask

  initial begin
    run("high only in the range", 8'b0011_1000);
    run("low only at the lower bound", 8'b1101_1111);
    run("low only at the upper bound", 8'b1111_0111);
    run("low throughout", 8'b0000_0000);
    $finish;
  end
endmodule
