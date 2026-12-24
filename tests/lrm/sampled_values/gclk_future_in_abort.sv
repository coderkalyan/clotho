// A global clocking future function may be used in an abort condition. It needs no
// clock argument there, and it delays the action block as elsewhere.
module top;
  bit clk, g, r, ok;

  global clocking gcb @(posedge g);
  endclocking

  assert property (@(posedge clk) accept_on ($rising_gclk(r)) ok)
    $display("pass at %0d", $time);
    else $display("fail at %0d", $time);

  initial begin
    #10 clk = 1;              // 10: r=0
    #5 r = 1;
    #5 g = 1;                 // 20: r=1
    #5;
  end
endmodule
