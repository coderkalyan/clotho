// 23.11, 6.10: an undeclared name in the connections of a bind declares an implicit net in
// the target. Binds that use the same name share the net, whatever their order.
module tgt;
endmodule

module drv(output wire o);
  assign o = 1'b1;
endmodule

module mon(input wire d);
endmodule

module top;
  tgt a();
  bind tgt mon m1(n);
  bind tgt drv d1(n);
  bind tgt mon m2(nosuch);
  initial begin
    #1;
    $display("shared by two binds: %b", a.m1.d);
    $display("used by one: %b", a.m2.d);
  end
endmodule
