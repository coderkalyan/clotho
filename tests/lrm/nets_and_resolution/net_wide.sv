// 6.7.1: every bit is resolved on its own whatever the width of the net: widths that do not
// fill a machine word, and widths above 32 and 64 bits.
module top;
  wire [23:0] a;
  wire [39:0] b;
  wire [71:0] c;
  tri1 [71:0] t;
  wire [71:0] d;
  wand [71:0] e;
  assign a = 24'bz;
  assign a[19:16] = 4'h5;
  assign b = 40'bz;
  assign b[35:32] = 4'h5;
  assign c = 72'bz;
  assign c[67:64] = 4'h5;
  assign t[35:32] = 4'h0;
  assign d = '1;
  assign d[67:64] = 4'h0;
  assign e = '1;
  assign e[67:64] = 4'h0;
  initial begin
    #1;
    $display("24 %h", a);
    $display("40 %h", b);
    $display("72 %h", c);
    $display("tri1 72 %h", t);
    $display("72 conflict %h", d);
    $display("wand 72 conflict %h", e);
  end
endmodule
