// 16.12.10: nexttime p and s_nexttime p evaluate p beginning at the next tick.
module top;
  bit clk, start, a;
  int pass_weak, fail_weak, pass_strong, fail_strong;

  assert property (@(posedge clk) start |-> nexttime a) else fail_weak++;
  cover property (@(posedge clk) start and (nexttime a)) pass_weak++;
  assert property (@(posedge clk) start |-> s_nexttime a) else fail_strong++;
  cover property (@(posedge clk) start and (s_nexttime a)) pass_strong++;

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
    $display("%s, nexttime: pass=%0d fail=%0d", what, pass_weak, fail_weak);
    $display("%s, s_nexttime: pass=%0d fail=%0d", what, pass_strong, fail_strong);
  endtask

  initial begin
    run("only at the next tick", 8'b0100_0000);
    run("at every tick but the next", 8'b1011_1111);
    $finish;
  end
endmodule
