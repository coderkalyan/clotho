// 14.16, 4.4.2.8: a drive from a program takes effect in the Re-NBA region of the
// current time step, after the Reactive and Re-Inactive regions.
module t;
  bit clk, v;
  clocking cb @(posedge clk);
    output v;
  endclocking
  program p;
    initial begin
      @(cb);
      cb.v <= 1;
      $display("after the statement: %b", v);
      #0 $display("after #0: %b", v);
      #1 $display("after #1: %b", v);
    end
  endprogram
  initial #5 clk = 1;
endmodule
