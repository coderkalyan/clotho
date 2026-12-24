// 6.16: a replication with a variable multiplier is a string, which cannot be
// assigned to a vector without a cast.
module t;
  int          n = 2;
  string       s1 = "a";
  string       s2 = "b";
  logic [31:0] r;
  initial begin
    s1 = {s1, s2};
    r = {n{"Hi"}};
    s2 = {n{"Hi"}};
    $display("%s %s %h", s1, s2, r);
  end
endmodule
