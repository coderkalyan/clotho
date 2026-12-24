// 6.7.1, 28.12.1: each bit of a vector has its own strength. The arrays of buf instances
// connect one instance to each bit.
// The second line rests on a ruling on 10.3.4: the strength of a continuous assignment to a
// vector net is legal and applies to every bit.
module top;
  logic [3:0] a, b;
  wire [3:0] w;
  wire [1:0] v;
  buf (highz1, strong0) s [3:0] (w, a);
  buf (weak1, weak0) k [3:0] (w, b);
  assign (pull1, pull0) v = 2'b11;
  assign v = 2'b00;
  initial begin
    a = 4'b1100;
    b = 4'b1010;
    #1;
    $display("gates %b", w);
    $display("assignments %b", v);
  end
endmodule
