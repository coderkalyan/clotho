// 16.12.2: weak(s) and strong(s) hold once s has a match, however many there
// are, and fail only when no match is possible any more.
module top;
  bit clk, start, a, b;
  int pass_weak, fail_weak, pass_strong, fail_strong;

  assert property (@(posedge clk) start |-> weak(a ##[1:2] b)) else fail_weak++;
  cover property (@(posedge clk) start and weak(a ##[1:2] b)) pass_weak++;
  assert property (@(posedge clk) start |-> strong(a ##[1:2] b)) else fail_strong++;
  cover property (@(posedge clk) start and strong(a ##[1:2] b)) pass_strong++;

  // Leftmost bit first, one bit per tick; the attempt starts at the first.
  task run(string what, bit [0:7] a_trace, bit [0:7] b_trace);
    pass_weak = 0;
    fail_weak = 0;
    pass_strong = 0;
    fail_strong = 0;
    for (int i = 0; i < 8; i++) begin
      start = (i == 0);
      a = a_trace[i];
      b = b_trace[i];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("%s, weak: pass=%0d fail=%0d", what, pass_weak, fail_weak);
    $display("%s, strong: pass=%0d fail=%0d", what, pass_strong, fail_strong);
  endtask

  initial begin
    run("two matches", 8'b1000_0000, 8'b0110_0000);
    run("only the longer match", 8'b1000_0000, 8'b0010_0000);
    run("b too late", 8'b1000_0000, 8'b1001_0000);
    $finish;
  end
endmodule
