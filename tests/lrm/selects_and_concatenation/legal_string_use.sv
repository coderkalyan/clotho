// 11.4.12.2, 6.16: a string concatenation is legal as a value, and only a
// constant multiplier makes a replication of literals fit a vector.
module t;
  int          n = 2;
  string       s1 = "a";
  string       s2 = "b";
  logic [31:0] r;
  initial begin
    s1 = {s1, s2};
    r = {2{"Hi"}};
    s2 = {n{"Hi"}};
    $display("%s %s %h", s1, s2, r);
  end
endmodule
