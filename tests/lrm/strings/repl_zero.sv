// A multiplier whose value is zero gives the empty string, constant or not,
// for strings and for literals.
module t;
  string a, s;
  int n;
  initial begin
    a = "ab";
    n = 0;
    s = "old";
    s = {n{a}};
    $display("variable, string [%s] %0d", s, s.len());
    s = "old";
    s = {n{"x"}};
    $display("variable, literal [%s] %0d", s, s.len());
    s = "old";
    s = {0{a}};
    $display("constant, string [%s] %0d", s, s.len());
    s = "old";
    s = {0{"Hi"}};
    $display("constant, literal [%s] %0d", s, s.len());
    s = {"<", {n{a}}, ">"};
    $display("nested [%s] %0d", s, s.len());
  end
endmodule
