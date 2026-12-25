// In a disable condition the clock shall be explicit, even with a default clocking.
module top;
  bit clk, rst, ok;

  default clocking cb @(posedge clk);
  endclocking

  assert property (disable iff ($rose(rst)) ok)
    else $display("checked at %0d", $time);

  initial begin
    #10 clk = 1;
    #5 clk = 0;
    rst = 1;
    #5 clk = 1;
    #5;
  end
endmodule
