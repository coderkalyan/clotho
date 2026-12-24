// 16.12.13: a range that begins at 0 includes the current tick. An operand that
// is x does not hold (16.6), so "not always !a" is not the same property.
module top;
  bit clk, start;
  logic a;
  int pass, fail;

  property p;
    eventually [0:1] a;
  endproperty

  assert property (@(posedge clk) start |-> p) else fail++;
  cover property (@(posedge clk) start and p) pass++;

  // Leftmost bit first, one bit per tick. The attempt starts at the first.
  task run(string what, logic [0:7] a_trace);
    pass = 0;
    fail = 0;
    for (int i = 0; i < 8; i++) begin
      start = (i == 0);
      a = a_trace[i];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("%s: pass=%0d fail=%0d", what, pass, fail);
  endtask

  initial begin
    run("only at the starting tick", 8'b1000_0000);
    run("only after the range", 8'b0011_1111);
    run("x, then 0", 8'bx000_0000);
    $finish;
  end
endmodule
