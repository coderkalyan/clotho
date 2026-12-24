// 14.16.2: of two drives in one time step only the last value reaches the
// variable. That value is the one it has, so it does not change.
module t;
  bit clk, v;
  clocking cb @(posedge clk);
    output v;
  endclocking
  initial #5 clk = 1;
  always @(v) $display("change to %b", v);
  initial begin
    @(cb);
    cb.v <= 1;
    cb.v <= 0;
    #1 $display("v=%b", v);
  end
endmodule
