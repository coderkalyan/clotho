// 16.12.11: the range says at which ticks the operand begins. The evaluation
// that begins at the last of them still counts when it ends after the range.
module top;
  bit clk, start, a, b;
  int pass, fail;

  property p;
    always [0:2] (a ##1 b);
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
    run("every evaluation holds", 8'b1110_0000, 8'b0111_0000);
    run("the last one fails", 8'b1110_0000, 8'b0110_0000);
    $finish;
  end
endmodule
