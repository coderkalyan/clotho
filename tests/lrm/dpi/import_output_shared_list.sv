// LRM 35.6.2, 9.4.2. An import's output argument changes its actual as an assignment does.
module t;
  import "DPI-C" function real frexp(input real x, output int e);
  int a, b, x;
  (* maybe_unused *) real m;
  always @(a or b) x = a + b;
  always @(a or b) m = frexp(real'(a), b);
  initial begin
    #1 b = 7;
    #1 a = 8;
    #1 $display("%0d", x);
  end
endmodule
