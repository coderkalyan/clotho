// 16.12.11, 16.12.13: each tick in the range of the outer operator begins its
// own evaluation of the inner one, whose range counts from that tick.
module top;
  bit clk, start, a;
  int pass, fail;

  property p;
    always [0:2] s_eventually [0:1] a;
  endproperty

  assert property (@(posedge clk) start |-> p) else fail++;
  cover property (@(posedge clk) start and p) pass++;

  // Leftmost bit first, one bit per tick.
  task run(string what, bit [0:7] start_trace, bit [0:7] a_trace);
    pass = 0;
    fail = 0;
    for (int i = 0; i < 8; i++) begin
      start = start_trace[i];
      a = a_trace[i];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("%s: pass=%0d fail=%0d", what, pass, fail);
  endtask

  initial begin
    run("in every pair of ticks", 8'b1000_0000, 8'b0101_0000);
    run("not in the second pair", 8'b1000_0000, 8'b1001_0000);
    $finish;
  end
endmodule
