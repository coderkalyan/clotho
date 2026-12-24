// 23.3.3.8, 10.7, 11.8.4, 6.6.1: each narrow signed output on a wider net is
// sign-extended on its own, z included, before the drivers are resolved.
module child(input signed [3:0] i, output signed [3:0] o);
  assign o = i;
endmodule

module top;
  logic signed [3:0] a = -4'sd1, b = -4'sd1;
  wire [7:0] w, s;
  child c0(a, w);
  child c1(b, w);
  child c2(a, s[7:0]);
  assign s = 8'bzzzzzzzz;

  initial begin
    #1 $display("both -1: %b", w);
    $display("part-select and assign: %b", s);
    b = 4'bzzzz;
    #1 $display("-1 and z: %b", w);
    b = 4'sd1;
    #1 $display("-1 and 1: %b", w);
  end
endmodule
