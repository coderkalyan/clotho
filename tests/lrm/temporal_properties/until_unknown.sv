// 16.12.12, 16.6: an operand of until that is x does not hold.
module top;
  bit clk, start;
  logic a, b;
  int pass, fail;

  property p;
    a until b;
  endproperty

  assert property (@(posedge clk) start |-> p) else fail++;
  cover property (@(posedge clk) start and p) pass++;

  // Leftmost bit first, one bit per tick. The attempt starts at the first.
  task run(string what, logic [0:7] a_trace, logic [0:7] b_trace);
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
    run("a is 0 and b is x", 8'b0000_0000, 8'bx000_0000);
    run("a is x and b is 0", 8'bx000_0000, 8'b0000_0000);
    $finish;
  end
endmodule
