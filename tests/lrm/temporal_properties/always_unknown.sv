// 16.12.11, 16.6: an operand that is x does not hold, so always fails. An
// implementation that waits for !a to be true misses it.
module top;
  bit clk, start;
  logic a;
  int pass, fail;

  property p;
    always [0:1] a;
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
    run("x at the second tick", 8'b1x11_1111);
    $finish;
  end
endmodule
