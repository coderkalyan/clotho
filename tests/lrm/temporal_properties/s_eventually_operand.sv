// 16.12.13: the operand is evaluated beginning at each tick in the range. One
// evaluation may fail while a later one holds, and may end after the range.
module top;
  bit clk, start, a, b;
  int pass, fail;

  property p;
    s_eventually [1:2] (a ##2 b);
  endproperty

  assert property (@(posedge clk) start |-> p) else fail++;
  cover property (@(posedge clk) start and p) pass++;

  // Leftmost bit first, one bit per tick. The attempt starts at the first.
  task run(string what, bit [0:7] a_trace, bit [0:7] b_trace);
    pass = 0;
    fail = 0;
    for (int i = 0; i < 8; i++) begin
      start = (i == 0);
      a = a_trace[i];
      b = b_trace[i];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("%s: pass=%0d fail=%0d", what, pass, fail);
  endtask

  initial begin
    run("the second evaluation holds", 8'b0110_0000, 8'b0000_1000);
    run("only one begun too late holds", 8'b0111_0000, 8'b0000_0100);
    $finish;
  end
endmodule
