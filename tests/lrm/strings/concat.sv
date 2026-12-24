// A concatenation with a string operand is a string of all the characters,
// and the target takes its length.
module t;
  string a, b, e, s;
  initial begin
    a = "hello";
    b = "world";
    s = {a, " ", b};
    $display("three [%s] %0d", s, s.len());
    s = {"<", {a, "-"}, e, "", b, ">"};
    $display("nested [%s] %0d", s, s.len());
    s = {e, "x"};
    $display("shrinking [%s] %0d", s, s.len());
    $display("equal %b", {a, "!"} == "hello!");
  end
endmodule
