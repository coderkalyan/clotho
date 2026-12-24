// A net port without a net type has the default net type in force at its module,
// also when it has a data type. Drivers 0 and 1 give 1 on wor, 0 on wand, x on wire.
`default_nettype wor
module ansi(output a, inout logic b, output wire c);
  assign a = 1'b0;
  assign a = 1'b1;
  assign b = 1'b0;
  assign b = 1'b1;
  assign c = 1'b0;
  assign c = 1'b1;
endmodule

module nonansi(a);
  output a;
  assign a = 1'b0;
  assign a = 1'b1;
endmodule

`default_nettype wand
module later(output a);
  assign a = 1'b0;
  assign a = 1'b1;
endmodule

`default_nettype wire
module top;
  ansi u1(.a(), .b(), .c());
  nonansi u2(.a());
  later u3(.a());
  initial begin
    #1;
    $display("no type %b", u1.a);
    $display("data type %b", u1.b);
    $display("explicit wire %b", u1.c);
    $display("non-ANSI %b", u2.a);
    $display("after second directive %b", u3.a);
  end
endmodule
