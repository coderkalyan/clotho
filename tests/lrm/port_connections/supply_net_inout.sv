// Table 23-1, 28.15.3: a supply net dominates any other net joined to it, inside
// or outside, and overrides that net's strong driver.
module ground_inside(inout supply0 p);
endmodule

module power_outside(inout wire p);
  assign p = 1'b0;
endmodule

module top;
  tri1 a;
  assign a = 1'b1;
  supply1 b;
  ground_inside i(a);
  power_outside o(b);

  initial begin
    #1 $display("supply0 inside %v %v", a, i.p);
    $display("supply1 outside %v %v", b, o.p);
  end
endmodule
