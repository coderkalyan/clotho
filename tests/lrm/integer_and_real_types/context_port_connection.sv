// 10.8, 23.3.3: input and output port connections convert between the type of the
// port and the type of the expression or variable connected to it.
module child(input integer i, input logic [7:0] w,
             output int o, output real q);
  assign o = 7;
  assign q = 2.5;
endmodule

module top;
  real               r;
  logic signed [3:0] s;
  real               from_int;
  int                from_real;
  child u (.i(r), .w(s), .o(from_int), .q(from_real));
  initial begin
    r = 3.5;
    s = 4'sb1110;
    #1;
    $display("real to integer %0d", u.i);
    $display("sign extended %b", u.w);
    $display("int to real %.2f", from_int / 2);
    $display("real to int %0d", from_real);
  end
endmodule
