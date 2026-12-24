// 11.3.6: a condition can assign, and tests the value assigned.
// Syntax 9-5: the condition of a wait is an expression, not an event expression.
module top;
  int a, b;
  initial begin
    a = 1;
    b = 5;
    if ((a = b)) b = (a += 1);
    $display("true a=%0d b=%0d", a, b);
    a = 0;
    b = 0;
    if ((a = b)) b = (a += 1);
    $display("false a=%0d b=%0d", a, b);
    b = 3;
    wait ((a = b));
    $display("wait a=%0d b=%0d", a, b);
  end
endmodule
