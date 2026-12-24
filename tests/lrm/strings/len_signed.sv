// len() returns an int, so len() - 1 of an empty string is negative.
module t;
  string s;
  int n;
  initial begin
    $display("%b", s.len() - 1 < 0);
    for (int i = s.len() - 1; i >= 0; i--) n = n + 1;
    $display("iterations=%0d", n);
  end
endmodule
