// 10.9, 7.6: a pattern on the left is a fixed-size target, so it takes a queue of that many elements;
// the number is known at run time only.
module top;
  int q [$];
  int a, b;
  initial begin
    q = '{1, 2};
    '{a, b} = q;
    $display("a=%0d b=%0d", a, b);
  end
endmodule
