// 18.12: every argument gets a random value over its whole range.
module top;
  bit [15:0] a, a_or, a_and;
  bit [99:0] b, b_or, b_and;
  bit        c, c_or, c_and;
  int        failed;

  initial begin
    a_and = '1;
    b_and = '1;
    c_and = '1;
    repeat (100) begin
      if (std::randomize(a, b, c) != 1) failed++;
      a_or |= a;  a_and &= a;
      b_or |= b;  b_and &= b;
      c_or |= c;  c_and &= c;
    end
    $display("failed=%0d", failed);
    $display("a: all bits seen 1: %0d, seen 0: %0d", a_or == '1, a_and == '0);
    $display("b: all bits seen 1: %0d, seen 0: %0d", b_or == '1, b_and == '0);
    $display("c: all bits seen 1: %0d, seen 0: %0d", c_or == '1, c_and == '0);
  end
endmodule
