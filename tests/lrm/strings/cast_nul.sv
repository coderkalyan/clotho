// Zero characters of a cast integral value are removed wherever they are.
module t;
  int i;
  bit [23:0] b;
  string s;
  initial begin
    i = 65;
    s = string'(i);
    $display("[%s] %0d", s, s.len());
    b = 24'h410042;
    s = string'(b);
    $display("[%s] %0d", s, s.len());
    i = 0;
    s = string'(i);
    $display("[%s] %0d", s, s.len());
  end
endmodule
