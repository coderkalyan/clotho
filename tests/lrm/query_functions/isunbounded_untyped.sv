// 20.6.3, 6.20.7: a parameter without a type can be overridden with $.
module sub #(parameter P = 1);
  bit r = $isunbounded(P);
endmodule

module top;
  sub      u0();
  sub #($) u1();
  initial begin
    #1;
    $display("default %b", u0.r);
    $display("$ %b", u1.r);
  end
endmodule
