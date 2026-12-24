// A later timeunits declaration must match the earlier one.
module top;
  timeunit 1ns / 1ps;
  logic a;
  timeunit 10ns / 1ps;
endmodule
