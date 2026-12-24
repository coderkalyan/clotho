// Two implicit ports of one name can be connected by that name.
module m(a, a);
  input a;
endmodule

module top;
  logic d;
  m u(.a(d));
  initial begin
    d = 1'b1;
    #1;
    $display("%b", u.a);
    d = 1'b0;
    #1;
    $display("%b", u.a);
  end
endmodule
