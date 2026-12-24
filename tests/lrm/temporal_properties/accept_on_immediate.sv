// 16.12.14, 16.14.3: accept_on works at the granularity of the time step, so an
// abort between two ticks completes the attempt without waiting for the next.
module top;
  bit clk, start, a, r;
  int pass;

  cover property (@(posedge clk) start and (accept_on (r) ##2 a)) pass++;

  initial begin
    start = 1;
    #5 clk = 1;
    #5 clk = 0;
    start = 0;
    #5 r = 1;
    #5 r = 0;
    #5 $display("before the next tick: pass=%0d", pass);
    repeat (3) begin
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("three ticks later: pass=%0d", pass);
    $finish;
  end
endmodule
