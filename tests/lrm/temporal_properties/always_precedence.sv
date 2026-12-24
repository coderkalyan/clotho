// Table 16-3: always binds looser than until, so always a until b is
// always (a until b).
module top;
  bit clk, start, a, b;
  int fail;

  property p;
    always a until b;
  endproperty

  assert property (@(posedge clk) start |-> p) else fail++;

  // Leftmost bit first, one bit per tick. The attempt starts at the first.
  task run(string what, bit [0:7] a_trace, bit [0:7] b_trace);
    fail = 0;
    for (int i = 0; i < 8; i++) begin
      start = (i == 0);
      a = a_trace[i];
      b = b_trace[i];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("%s: fail=%0d", what, fail);
  endtask

  initial begin
    run("b at the starting tick, then neither", 8'b0000_0000, 8'b1000_0000);
    $finish;
  end
endmodule
