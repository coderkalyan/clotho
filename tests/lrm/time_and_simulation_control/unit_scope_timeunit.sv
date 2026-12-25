// Without a `timescale, a module takes the unit and precision of the
// compilation unit, also next to a module that declares its own.
timeunit 10us / 1us;

module own;
  timeunit 1us / 1us;
  initial #50 $display("own unit %0d", $time);
endmodule

module top;
  own u();
  initial begin
    #30us $display("unit %0d", $time);
    #1.26 $display("precision %0.2f", $realtime);
  end
endmodule
