module top;
  byte b [2];
  shortint s [2];
  int i [2];
  longint l [2];
  integer g [2];
  time t [2];
  initial begin
    b[1] = 8'h80;
    s[1] = 16'h8000;
    i[1] = 32'h8000_0000;
    l[1] = 64'h8000_0000_0000_0000;
    g[1] = 32'h8000_0000;
    t[1] = 64'hFFFF_FFFF_FFFF_FFFF;
    $display("byte %0d %0d", b[0], b[1]);
    $display("shortint %0d %0d", s[0], s[1]);
    $display("int %0d %0d", i[0], i[1]);
    $display("longint %0d %0d", l[0], l[1]);
    $display("integer %0d %0d", g[0], g[1]);
    $display("time %0d %0d", t[0], t[1]);
  end
endmodule
