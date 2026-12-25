// 16.12.14: accept_on decides its own operand, not the whole attempt: the other
// operand of the conjunction is still checked.
module top;
  bit clk, start, a, b, r;
  int pass, fail;

  property p;
    (accept_on (r) ##2 a) and (##3 b);
  endproperty

  assert property (@(posedge clk) start |-> p) else fail++;
  cover property (@(posedge clk) start and p) pass++;

  // Leftmost bit first, one bit per tick; the attempt starts at the first.
  task run(string what, bit [0:7] a_trace, bit [0:7] b_trace, bit [0:7] r_trace);
    pass = 0;
    fail = 0;
    for (int i = 0; i < 8; i++) begin
      start = (i == 0);
      a = a_trace[i];
      b = b_trace[i];
      r = r_trace[i];
      #5 clk = 1;
      #5 clk = 0;
      r = 0;
      #5;
    end
    $display("%s: pass=%0d fail=%0d", what, pass, fail);
  endtask

  initial begin
    run("the other fails", 8'b0000_0000, 8'b0000_0000, 8'b0100_0000);
    run("the other holds", 8'b0000_0000, 8'b0001_0000, 8'b0100_0000);
    $finish;
  end
endmodule
