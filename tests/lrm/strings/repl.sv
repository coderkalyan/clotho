// Replication of strings, with a constant and with a variable multiplier.
module t;
  string a, s;
  int n;
  initial begin
    a = "ab";
    s = {2{a}};
    $display("[%s] %0d", s, s.len());
    n = 3;
    s = {n{a, "-"}};
    $display("[%s] %0d", s, s.len());
    s = {n{"boo "}};
    $display("[%s] %0d", s, s.len());
  end
endmodule
