// A disable condition is not part of a property_expr or a sequence_expr, so a
// global clocking future function shall not be used in it.
module top;
  bit clk, g, rst, v;

  global clocking gcb @(posedge g);
  endclocking

  assert property (@(posedge clk) disable iff ($future_gclk(rst)) v)
    else $display("failed");

  initial begin
    #10 clk = 1;
    #10 g = 1;
    #5;
  end
endmodule
