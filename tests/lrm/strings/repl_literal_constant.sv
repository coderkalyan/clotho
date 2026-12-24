// Literals replicated by a nonzero constant form an integral value, which is
// converted when it is assigned to a string.
module t;
  bit [31:0] r;
  string s;
  initial begin
    r = {2{"Hi"}};
    $display("%h", r);
    s = {2{"Hi"}};
    $display("[%s] %0d", s, s.len());
  end
endmodule
