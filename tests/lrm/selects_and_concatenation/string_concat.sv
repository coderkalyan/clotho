// 11.4.12.2: with a string operand the result is a string, and the target is
// resized to it, longer or shorter, even when it is also an operand.
module t;
  string hello = "hello";
  string s;
  initial begin
    s = {hello, " ", "world"};
    $display("[%s] %0d", s, s.len());
    s = {s, " and goodbye"};
    $display("[%s] %0d", s, s.len());
    s = {hello, "!"};
    $display("[%s] %0d", s, s.len());
  end
endmodule
