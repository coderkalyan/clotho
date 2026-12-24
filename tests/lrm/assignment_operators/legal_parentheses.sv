// 11.3.6: assignments within expressions are in parentheses; = can take a delay as a statement.
module top;
  int a, b, c;
  initial begin
    c = 3;
    a = (b = c);
    if ((a = b)) $display("taken");
    a = #1 c;
    $display("a=%0d b=%0d c=%0d", a, b, c);
  end
endmodule
