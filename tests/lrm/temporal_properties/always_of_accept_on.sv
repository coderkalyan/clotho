// 16.12.11, 16.12.14: always begins an evaluation of its operand at each tick of
// the range, and an abort ends only the evaluations begun by then.
module top;
  bit clk, start, a, r;
  int pass, fail;

  property p;
    always [0:2] (accept_on (r) ##2 a);
  endproperty

  assert property (@(posedge clk) start |-> p) else fail++;
  cover property (@(posedge clk) start and p) pass++;

  // Leftmost bit first, one bit per tick. The attempt starts at the first, and
  // r, high at the second, spares the evaluations begun at these two ticks.
  task run(string what, bit [0:7] a_trace);
    pass = 0;
    fail = 0;
    for (int i = 0; i < 8; i++) begin
      start = (i == 0);
      a = a_trace[i];
      r = (i == 1);
      #5 clk = 1;
      #5 clk = 0;
      r = 0;
      #5;
    end
    $display("%s: pass=%0d fail=%0d", what, pass, fail);
  endtask

  initial begin
    run("the third evaluation holds", 8'b0000_1000);
    run("the third evaluation fails", 8'b0000_0000);
    $finish;
  end
endmodule
