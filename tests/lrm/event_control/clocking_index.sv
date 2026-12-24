// 14.15: the index of a clocking block input is evaluated once, when the event
// control is reached. Changing it during the wait has no effect.
module top;
  logic clk = 0;
  logic [1:0] v = 2'b00;
  int i = 0;

  clocking cb @(posedge clk);
    input v;
  endclocking

  initial #7 @(cb.v[i]) $display("change at %0d", $time);

  initial begin
    #5 clk = 1;    // t=5, samples 00
    #3 i = 1;      // t=8
    #2 clk = 0;
    #2 v = 2'b10;  // t=12
    #3 clk = 1;    // t=15, bit 1 changes
    #5 clk = 0;
    #2 v = 2'b11;  // t=22
    #3 clk = 1;    // t=25, bit 0 changes
  end
endmodule
