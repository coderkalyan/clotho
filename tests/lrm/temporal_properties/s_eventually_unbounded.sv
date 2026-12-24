// 16.12.13: s_eventually[2:$] p requires p at the second tick after the starting
// one or later; p before that does not count.
module top;
  bit clk, start, a;
  int pass, fail;

  property p;
    s_eventually [2:$] a;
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
    run("only at the lower bound", 8'b1000_0000, 8'b0010_0000);
    run("only before the range", 8'b1000_0000, 8'b1100_0000);
    run("then in it", 8'b0000_0000, 8'b0000_0100);
    $finish;
  end
endmodule
