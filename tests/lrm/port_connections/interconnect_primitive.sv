// 23.3.3.7.2: a primitive terminal treats an interconnect net as a scalar wire,
// so primitives alone are enough to give the net a type.
module top;
  logic a = 1'b1;
  interconnect n;
  wire o;
  buf b(n, a);
  not i(o, n);

  initial begin
    #1 $display("%b", o);
    a = 1'b0;
    #1 $display("%b", o);
  end
endmodule
