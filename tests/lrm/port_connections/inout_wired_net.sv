// 23.3.3.7, 4.9.6, 6.6.3: through an inout port, a wand or wor resolves by its own
// type all the drivers of the wire joined to it, not the wire's resolved x. This
// holds whether or not the two are merged; only the wand and the wor are read.
module wand_inside(inout wand p);
endmodule

module wire_inside(inout wire p);
  assign p = 1'b0;
  assign p = 1'b1;
endmodule

module top;
  wire a;
  assign a = 1'b0;
  assign a = 1'b1;
  wand_inside i(a);

  wor b;
  wire_inside o(b);

  initial begin
    #1 $display("wand inside %b", i.p);
    $display("wor outside %b", b);
  end
endmodule
