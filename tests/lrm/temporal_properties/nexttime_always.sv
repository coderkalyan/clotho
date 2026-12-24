// 16.12.10, example p3: nexttime always a requires a at every tick from the
// next one on, and not at the starting tick.
module top;
  bit clk, start, a;
  int pass, fail;

  property p;
    nexttime always a;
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
    run("low at the start, then high", 8'b1000_0000, 8'b0111_1111);
    run("low once, later", 8'b0000_0000, 8'b1110_1111);
    $finish;
  end
endmodule
