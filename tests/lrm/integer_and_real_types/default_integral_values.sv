// 6.8 Table 6-7: 4-state integral variables start as x, 2-state ones as 0.
module top;
  logic  [3:0] c;
  reg          r;
  integer      n;
  time         t;
  logic [99:0] wc;
  bit    [3:0] b;
  byte         y;
  shortint     s;
  int          i;
  longint      l;
  bit   [99:0] wb;
  initial begin
    $display("logic %b", c);
    $display("reg %b", r);
    $display("integer %h", n);
    $display("time %h", t);
    $display("logic, 100 bits %h", wc);
    $display("bit %b", b);
    $display("byte %h", y);
    $display("shortint %h", s);
    $display("int %h", i);
    $display("longint %h", l);
    $display("bit, 100 bits %h", wb);
  end
endmodule
