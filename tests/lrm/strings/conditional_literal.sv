// Two literals chosen by ?: each become a string when the result is used as
// one: no padding, and "" when the condition is unknown.
module t;
  string s;
  logic c;
  initial begin
    c = 0;
    s = c ? "yes" : "no";
    $display("false [%s] %0d", s, s.len());
    c = 1;
    s = c ? "yes" : "no";
    $display("true [%s] %0d", s, s.len());
    c = 1'bx;
    s = c ? "yes" : "no";
    $display("unknown [%s] %0d", s, s.len());
    c = 1;
    s = "v";
    s = {s, c ? "a" : "bc"};
    $display("operand [%s] %0d", s, s.len());
  end
endmodule
