// A literal used with a string operand is converted to string first, which
// removes its "\0" characters.
module t;
  string s, u;
  initial begin
    s = "ab";
    $display("right=%b", s == "a\0b");
    $display("left=%b", "ab\0" == s);
    u = {s, "\0c"};
    $display("[%s] %0d", u, u.len());
  end
endmodule
