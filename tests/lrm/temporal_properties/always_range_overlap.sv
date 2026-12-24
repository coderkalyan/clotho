// 16.12.11: the range counts from the starting tick of each attempt, also when
// attempts overlap.
module top;
  bit clk, start, a;
  int pass, fail;

  property p;
    always [1:2] a;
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
    run("both hold", 8'b1100_0000, 8'b0111_0000);
    run("the second fails", 8'b1100_0000, 8'b0110_0000);
    $finish;
  end
endmodule
