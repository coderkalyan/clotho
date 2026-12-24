// 11.3.6: an assignment within an expression needs parentheses, so a = b = c is illegal.
module top;
  int a, b, c;
  initial begin
    c = 3;
    a = b = c;
    if ((a = b)) $display("taken");
    a = #1 c;
    $display("a=%0d b=%0d c=%0d", a, b, c);
  end
endmodule
