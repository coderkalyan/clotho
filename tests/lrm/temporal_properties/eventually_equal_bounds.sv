// 16.12.13: the minimum of the range of eventually and s_eventually may equal the
// maximum; the range is then one tick.
module top;
  bit clk, start, a;
  int pass_weak, fail_weak, pass_strong, fail_strong;

  assert property (@(posedge clk) start |-> eventually [2:2] a) else fail_weak++;
  cover property (@(posedge clk) start and (eventually [2:2] a)) pass_weak++;
  assert property (@(posedge clk) start |-> s_eventually [2:2] a) else fail_strong++;
  cover property (@(posedge clk) start and (s_eventually [2:2] a)) pass_strong++;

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
    $display("%s, eventually: pass=%0d fail=%0d", what, pass_weak, fail_weak);
    $display("%s, s_eventually: pass=%0d fail=%0d", what, pass_strong, fail_strong);
  endtask

  initial begin
    run("high only at the second tick after", 8'b0010_0000);
    run("low only at that tick", 8'b1101_1111);
    $finish;
  end
endmodule
