// 26.4: a non-ANSI module header takes imports; they serve the port declarations in the body.
package p;
  typedef logic [3:0] nibble_t;
endpackage

module inverter import p::nibble_t; (i, o);
  input nibble_t i;
  output nibble_t o;
  assign o = ~i;
endmodule

module top;
  logic [3:0] i = 4'b0110;
  logic [3:0] o;
  inverter u(.i(i), .o(o));
  initial #1 $display("o %b", o);
endmodule
