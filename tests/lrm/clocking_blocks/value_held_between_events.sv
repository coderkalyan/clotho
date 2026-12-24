`timescale 1ns/1ns
// Between clocking events a clockvar keeps the value of the last sample. Processes that read
// it, also through a function, follow the samples and not the signal.
module top;
  bit clk = 0;
  int v = 1;
  int w;
  int y;

  clocking cb @(posedge clk);
    input v;
  endclocking

  function automatic int twice();
    return 2 * cb.v;
  endfunction

  assign w = cb.v + 1;
  always_comb y = twice();

  task show;
    $display("at %0d: signal %0d, clockvar %0d, assign %0d, function %0d",
             $time, v, cb.v, w, y);
  endtask

  initial begin
    #10 clk = 1;
    #2  v = 2;
    #3  show();
    #5  clk = 0;
    #5  show();
    #5  clk = 1;
    #1  show();
  end
endmodule
