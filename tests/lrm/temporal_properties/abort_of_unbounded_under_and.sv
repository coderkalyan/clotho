// 16.12.14, 16.12.5: an abort operator over an operand that has no last tick may
// itself be an operand of and.
module top;
  bit clk, a, b, r;
  bit start_always, start_until;
  int pass;

  cover property (@(posedge clk) start_always and (accept_on (r) always a)) pass++;
  cover property (@(posedge clk) start_until and (reject_on (r) (a until b))) pass++;

  // Leftmost bit first, one bit per tick; one property is tried, from tick 0.
  task run(string what, bit use_until, bit [0:7] a_trace, bit [0:7] b_trace,
           bit [0:7] r_trace);
    pass = 0;
    for (int i = 0; i < 8; i++) begin
      start_always = (i == 0) && !use_until;
      start_until = (i == 0) && use_until;
      a = a_trace[i];
      b = b_trace[i];
      r = r_trace[i];
      #5 clk = 1;
      #5 clk = 0;
      r = 0;
      #5;
    end
    $display("%s: pass=%0d", what, pass);
  endtask

  initial begin
    run("accept_on always, abort before a ends",
        1'b0, 8'b1111_0000, 8'b0000_0000, 8'b0010_0000);
    run("accept_on always, abort after a ends",
        1'b0, 8'b1011_1111, 8'b0000_0000, 8'b0010_0000);
    run("reject_on until, abort before b",
        1'b1, 8'b1110_0000, 8'b0001_0000, 8'b0100_0000);
    run("reject_on until, no abort",
        1'b1, 8'b1110_0000, 8'b0001_0000, 8'b0000_0000);
    $finish;
  end
endmodule
