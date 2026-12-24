// 16.12.12: a until_with b and a s_until_with b require a at every tick up to
// and including the tick of b.
module top;
  bit clk, start, a, b;
  int pass_weak, fail_weak, pass_strong, fail_strong;

  assert property (@(posedge clk) start |-> a until_with b) else fail_weak++;
  cover property (@(posedge clk) start and (a until_with b)) pass_weak++;
  assert property (@(posedge clk) start |-> a s_until_with b) else fail_strong++;
  cover property (@(posedge clk) start and (a s_until_with b)) pass_strong++;

  // Leftmost bit first, one bit per tick.
  task run(string what, bit [0:7] start_trace, bit [0:7] a_trace, bit [0:7] b_trace);
    pass_weak = 0;
    fail_weak = 0;
    pass_strong = 0;
    fail_strong = 0;
    for (int i = 0; i < 8; i++) begin
      start = start_trace[i];
      a = a_trace[i];
      b = b_trace[i];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("%s, until_with: pass=%0d fail=%0d", what, pass_weak, fail_weak);
    $display("%s, s_until_with: pass=%0d fail=%0d", what, pass_strong, fail_strong);
  endtask

  initial begin
    run("both at the start", 8'b1000_0000, 8'b1000_0000, 8'b1000_0000);
    run("b at the start, a after it", 8'b1000_0000, 8'b0111_1111, 8'b1000_0000);
    run("a up to the tick of b", 8'b1000_0000, 8'b1111_0000, 8'b0001_0000);
    run("a up to the tick before b", 8'b1000_0000, 8'b1110_0000, 8'b0001_0000);
    run("a so far, no b", 8'b1000_0000, 8'b1111_1111, 8'b0000_0000);
    run("then a ends", 8'b0000_0000, 8'b1100_0000, 8'b0000_0000);
    $finish;
  end
endmodule
