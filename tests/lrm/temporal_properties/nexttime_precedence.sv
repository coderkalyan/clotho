// Table 16-3: nexttime binds tighter than or, so nexttime a or b is
// (nexttime a) or b.
module top;
  bit clk, start, a, b;
  int pass, fail;

  property p;
    nexttime a or b;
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
    run("b at the starting tick", 8'b0000_0000, 8'b1000_0000);
    run("b at the next tick", 8'b0000_0000, 8'b0100_0000);
    $finish;
  end
endmodule
