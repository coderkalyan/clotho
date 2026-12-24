// A global clocking future function shall not be used in an action block.
module top;
  bit clk, g, ok;
  int v;

  global clocking gcb @(posedge g);
  endclocking

  assert property (@(posedge clk) ok)
    else $display("%0d: future=%0d", $time, $future_gclk(v));

  initial begin
    v = 1;
    #10 g = 1;
    #5 clk = 1;
    #5;
  end
endmodule
