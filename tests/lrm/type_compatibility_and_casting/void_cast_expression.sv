// void'( ) takes a function call, not any other expression.
module top;
  int x = 1;
  initial begin
    void'(x + 1);
    $display("x %0d", x);
  end
endmodule
