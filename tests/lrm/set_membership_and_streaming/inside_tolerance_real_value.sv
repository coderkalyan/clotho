// 11.4.13: a tolerance range around an integral A is integral, also for a real left operand.
module top;
  real r;
  initial begin
    r = 8.0;
    $display("real value, integral A %.2f %b", r, r inside {[7 +/- 1.75]});
    r = 8.5;
    $display("real value, integral A %.2f %b", r, r inside {[7 +/- 1.75]});
  end
endmodule
