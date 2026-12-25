// 20.5: $shortrealtobits and $bitstoshortreal use the 32-bit single
// precision pattern; the vector is unsigned, and x bits are read as 0.
module top;
  shortreal s;
  real r;
  logic [31:0] v;
  logic [39:0] wide;
  initial begin
    s = 0.1;
    $display("0.1 %h", $shortrealtobits(s));
    s = -1.5;
    wide = $shortrealtobits(s);
    $display("bits %0d", $bits($shortrealtobits(s)));
    $display("widened %h", wide);
    v = 32'h3dcccccd;
    r = $bitstoshortreal(v);
    $display("as double %h", $realtobits(r));
    v = 32'h3fx00000;
    r = $bitstoshortreal(v);
    $display("unknown bits %0.3f", r);
  end
endmodule
