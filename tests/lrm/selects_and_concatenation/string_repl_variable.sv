// 11.4.12.2, 6.16 (Table 6-9): a string replication takes a variable
// multiplier, which makes the result a string even over literals; zero copies
// are the empty string.
module t;
  int    n;
  string s = "ab";
  string r;
  initial begin
    n = 3;
    r = {n{"boo "}};
    $display("literal [%s] %0d", r, r.len());
    n = 2;
    r = {n{s, "-"}};
    $display("operands [%s] %0d", r, r.len());
    r = {"<", {n{"cd"}}, ">"};
    $display("nested [%s] %0d", r, r.len());
    n = 0;
    r = {n{"boo "}};
    $display("zero [%s] %0d", r, r.len());
  end
endmodule
