// Ruling on 11.4.14: an argument of $display has no type to assign to, so an uncast stream is an error there.
module top;
  logic [31:0] w;
  initial $display("%h", {<<8{w}});
endmodule
