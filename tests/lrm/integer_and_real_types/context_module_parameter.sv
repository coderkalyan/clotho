// 10.8, 6.20.2: the default and the override of a parameter with an explicit type
// convert to that type.
module child #(parameter int P = 2.5, parameter real R = 5,
               parameter bit [3:0] B = 4'b1x0z);
endmodule

module top;
  child d ();
  child #(.P(3.5), .R(7), .B(4'bz1x1)) o ();
  initial begin
    $display("default %0d %.2f %b", d.P, d.R / 2, d.B);
    $display("override %0d %.2f %b", o.P, o.R / 2, o.B);
  end
endmodule
