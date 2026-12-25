// 6.11.2: each x or z bit becomes 0; the other bits are kept.
module top;
  logic  [7:0] src;
  bit    [7:0] b;
  byte         y;
  shortint     s;
  int          i;
  longint      l;
  bit   [99:0] w;
  initial begin
    src = 8'b1x0z_z10x;
    b = src;
    y = src;
    s = {src, src};
    i = src;
    l = {src, 56'b0};
    w = {src, 92'b0};
    $display("bit %b", b);
    $display("byte %b", y);
    $display("shortint %h", s);
    $display("int %h", i);
    $display("longint %h", l);
    $display("100 bits %h", w);
  end
endmodule
