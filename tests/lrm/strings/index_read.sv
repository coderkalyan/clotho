// Index 0 is the leftmost character and N-1 the rightmost.
module t;
  string s;
  int i;
  initial begin
    s = "hello";
    $display("%c", s[0]);
    $display("%c", s[4]);
    i = 1;
    $display("%c", s[i]);
    $display("%0d", s[0]);
  end
endmodule
