// 16.12.11: always[2:$] p requires p at every tick from the second after the
// starting one on. It has no result while p holds.
module top;
  bit clk, start, a;
  int pass, fail;

  property p;
    always [2:$] a;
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
    run("low before the range", 8'b1000_0000, 8'b0011_1111);
    run("then low once", 8'b0000_0000, 8'b1111_0111);
    run("low only at the lower bound", 8'b1000_0000, 8'b1101_1111);
    $finish;
  end
endmodule
