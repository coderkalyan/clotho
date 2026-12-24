// 11.4.13 with 11.4.4 and 11.4.5: if one side is real, the integral side becomes real.
module top;
  int i;
  real r;
  initial begin
    i = 3;
    $display("integral in real value %b", i inside {2.5});
    $display("integral above real range %b", i inside {[1.0:2.75]});
    $display("integral in real range %b", i inside {[2.75:3.25]});
    r = 2.5;
    $display("real in integral values %b", r inside {2, 3});
    r = 3.0;
    $display("whole real in integral values %b", r inside {2, 3});
  end
endmodule
