// 26.4: an interface header takes imports for its parameters, ports and body.
package p;
  parameter int SIZE = 6;
  typedef logic [3:0] nibble_t;
endpackage

interface link import p::*; #(parameter int DEPTH = SIZE) (input nibble_t i);
  nibble_t copy;
  assign copy = i;
endinterface

module top;
  logic [3:0] i = 4'd9;
  link l(.i(i));
  initial #1 $display("depth %0d, copy %0d", l.DEPTH, l.copy);
endmodule
