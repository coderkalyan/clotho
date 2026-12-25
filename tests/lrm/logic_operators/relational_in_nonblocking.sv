// 11.4.4: after the first <= of a nonblocking assignment, a second <= is the
// relational operator.
module t;
  logic [3:0] a = 4'd2, b = 4'd3, q = 4'd9;
  initial begin
    q <= a <= b;
    #1 $display("a<=b: %0d", q);
    q <= b <= a;
    #1 $display("b<=a: %0d", q);
  end
endmodule
