// 16.12.14: an abort operator in a consequent acts from the start of the
// consequent's evaluation, not from the start of the attempt.
module top;
  bit clk, start, a, r;
  int fail;

  assert property (@(posedge clk) start ##1 1'b1 |-> reject_on (r) ##1 a) else fail++;

  // Leftmost bit first, one bit per tick. The attempt starts at the first and
  // its consequent at the second. r_after drives r between a tick and the next.
  task run(string what, bit [0:7] a_trace, bit [0:7] r_after);
    fail = 0;
    for (int i = 0; i < 8; i++) begin
      start = (i == 0);
      a = a_trace[i];
      #5 clk = 1;
      #5 clk = 0;
      #5 r = r_after[i];
      #5 r = 0;
      #5;
    end
    $display("%s: fail=%0d", what, fail);
  endtask

  initial begin
    run("during the antecedent", 8'b0010_0000, 8'b1000_0000);
    run("during the consequent", 8'b0010_0000, 8'b0100_0000);
    $finish;
  end
endmodule
