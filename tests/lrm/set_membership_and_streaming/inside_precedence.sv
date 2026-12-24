// Table 11-2: inside ranks with the relational operators and associates to the left.
module top;
  int three = 3;
  int five = 5;
  int zero = 0;
  initial begin
    $display("below + %0d", three + 1 inside {4});
    $display("below unary ! %0d", !five inside {1});
    $display("above == %0d", zero == five inside {1});
    $display("left with < %0d", five < three inside {0});
  end
endmodule
