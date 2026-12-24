// A default value reaches the port as a connected value would, converted to the type
// of the port, which may be a net or a variable and need not be a vector.
module m(input wire [7:0] a = '1, input wire [7:0] b = 4'sb1000,
         input var real r = 3, input var int n = 2.6);
  initial begin
    #1;
    $display("fill %h", a);
    $display("signed %h", b);
    $display("real %.1f", r);
    $display("int %0d", n);
  end
endmodule

module top;
  m u();
endmodule
