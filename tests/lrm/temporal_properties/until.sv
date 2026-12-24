// 16.12.12: a until b and a s_until b require a at every tick before the first
// b, and not at the tick of b itself. Each attempt is evaluated on its own.
module top;
  bit clk, start, a, b;
  int now;
  int pass_weak, fail_weak, at_weak, pass_strong, fail_strong, at_strong;

  assert property (@(posedge clk) start |-> a until b)
    else begin fail_weak++; at_weak = now; end
  cover property (@(posedge clk) start and (a until b))
    begin pass_weak++; at_weak = now; end
  assert property (@(posedge clk) start |-> a s_until b)
    else begin fail_strong++; at_strong = now; end
  cover property (@(posedge clk) start and (a s_until b))
    begin pass_strong++; at_strong = now; end

  // Leftmost bit first, one bit per tick. "at" is the tick of the last result.
  task run(string what, bit [0:7] start_trace, bit [0:7] a_trace, bit [0:7] b_trace);
    pass_weak = 0;
    fail_weak = 0;
    at_weak = -1;
    pass_strong = 0;
    fail_strong = 0;
    at_strong = -1;
    for (int i = 0; i < 8; i++) begin
      now = i;
      start = start_trace[i];
      a = a_trace[i];
      b = b_trace[i];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("%s, until: pass=%0d fail=%0d at=%0d", what, pass_weak, fail_weak, at_weak);
    $display("%s, s_until: pass=%0d fail=%0d at=%0d", what, pass_strong, fail_strong, at_strong);
  endtask

  initial begin
    run("b at the start, a never", 8'b1000_0000, 8'b0000_0000, 8'b1000_0000);
    run("a up to the tick before b", 8'b1000_0000, 8'b1110_0000, 8'b0001_0000);
    run("a ends one tick too early", 8'b1000_0000, 8'b1100_0000, 8'b0001_0000);
    run("a so far, no b", 8'b1000_0000, 8'b1111_1111, 8'b0000_0000);
    run("then a ends", 8'b0000_0000, 8'b1100_0000, 8'b0000_0000);
    run("two attempts before b", 8'b1100_0000, 8'b1100_0000, 8'b0010_0000);
    run("one before b, one after", 8'b1010_0000, 8'b1010_0000, 8'b0100_0000);
    $finish;
  end
endmodule
