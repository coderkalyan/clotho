// 20.6.3: the operand may be a hierarchical parameter name.
module sub #(parameter int P = 0);
endmodule

module top;
  sub      u0();
  sub #($) u1();
  initial begin
    $display("number %b", $isunbounded(u0.P));
    $display("$ %b", $isunbounded(u1.P));
  end
endmodule
