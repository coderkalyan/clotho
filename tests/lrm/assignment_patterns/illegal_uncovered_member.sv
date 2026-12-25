// 10.9.2: every member shall be covered by a name, a type or the default; y is not.
module top;
  struct { int x; int y; } s;
  initial begin
    s = '{x:1};
    $display("%0d", s.x);
  end
endmodule
