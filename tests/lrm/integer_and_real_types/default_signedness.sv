// 6.11.3: which types are signed when no signing is written.
module top;
  byte        y;
  shortint    s;
  int         i;
  longint     l;
  integer     n;
  time        t;
  bit   [7:0] b;
  logic [7:0] c;
  reg   [7:0] r;
  initial begin
    y = '1; s = '1; i = '1; l = '1; n = '1; t = '1; b = '1; c = '1; r = '1;
    $display("byte negative %b", y < 0);
    $display("shortint negative %b", s < 0);
    $display("int negative %b", i < 0);
    $display("longint negative %b", l < 0);
    $display("integer negative %b", n < 0);
    $display("time negative %b", t < 0);
    $display("bit negative %b", b < 0);
    $display("logic negative %b", c < 0);
    $display("reg negative %b", r < 0);
  end
endmodule
