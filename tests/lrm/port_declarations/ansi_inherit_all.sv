// A port that is only a name takes direction, kind and data type, with its sign and
// range, from the port before it.
module m(output var signed [5:0] a, b,
         output tri1 [1:0] c, d,
         input var integer e, f);
  initial begin
    b = 6'b100000;
    #1;
    $display("signed variable  %b", b >>> 3);
    $display("tri1             %b", d);
    $display("integer variable %h", f);
  end
endmodule

module top;
  m u();
endmodule
