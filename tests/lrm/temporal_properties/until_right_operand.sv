// 16.12.12: the left operand is needed up to the tick where an evaluation of
// the right operand that turns out true begins, not to the tick where it ends.
module top;
  bit clk, start, a, b, c;
  int pass, fail;

  property p;
    a until (b ##1 c);
  endproperty

  assert property (@(posedge clk) start |-> p) else fail++;
  cover property (@(posedge clk) start and p) pass++;

  // Leftmost bit first, one bit per tick. The attempt starts at the first.
  task run(string what, bit [0:7] a_trace, bit [0:7] b_trace, bit [0:7] c_trace);
    pass = 0;
    fail = 0;
    for (int i = 0; i < 8; i++) begin
      start = (i == 0);
      a = a_trace[i];
      b = b_trace[i];
      c = c_trace[i];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("%s: pass=%0d fail=%0d", what, pass, fail);
  endtask

  initial begin
    run("a ends where b ##1 c begins", 8'b1100_0000, 8'b0010_0000, 8'b0001_0000);
    run("a ends and c is missing", 8'b1100_0000, 8'b0010_0000, 8'b0000_0000);
    run("the second b ##1 c holds", 8'b1110_0000, 8'b0101_0000, 8'b0000_1000);
    $finish;
  end
endmodule
