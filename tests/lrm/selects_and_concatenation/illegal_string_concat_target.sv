// 11.4.12.2: a string concatenation is not allowed on the left-hand side of an
// assignment.
module t;
  int          n = 2;
  string       s1 = "a";
  string       s2 = "b";
  logic [31:0] r;
  initial begin
    {s1, s2} = "ab";
    r = {2{"Hi"}};
    s2 = {n{"Hi"}};
    $display("%s %s %h", s1, s2, r);
  end
endmodule
