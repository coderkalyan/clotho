// 11.3.6: an assignment within an expression cannot have a timing control.
module top;
  int a, b, c;
  initial begin
    c = 3;
    a = (b = #1 c);
    if ((a = b)) $display("taken");
    a = #1 c;
    $display("a=%0d b=%0d c=%0d", a, b, c);
  end
endmodule
