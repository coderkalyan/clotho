// Several ports can each be a select of one vector. Each follows its own bits, and
// the second step changes the bits of one port only.
module split_in(a[7:4], a[3:0]);
  input [7:0] a;
endmodule

module split_out(q[0], q[3:1], d);
  output [3:0] q;
  input [3:0] d;
  assign q = d;
endmodule

module top;
  logic [3:0] hi, lo, d;
  wire w0;
  wire [2:0] w1;
  split_in i(hi, lo);
  split_out o(w0, w1, d);
  initial begin
    hi = 4'ha;
    lo = 4'h5;
    d = 4'b1010;
    #1;
    $display("first: input %h output %b %b", i.a, w0, w1);
    lo = 4'h6;
    d = 4'b1011;
    #1;
    $display("low bits: input %h output %b %b", i.a, w0, w1);
    hi = 4'h3;
    d = 4'b0101;
    #1;
    $display("high bits: input %h output %b %b", i.a, w0, w1);
  end
endmodule
