// 16.8: an actual argument may reference a local variable in scope at the instance.
module top;
  bit clk, r;
  bit a;
  int d, q;
  int n;

  sequence s(x);
    q == x;
  endsequence

  property p;
    int v;
    @(posedge clk) disable iff (r)
      (a, v = d) ##2 s(v);
  endproperty

  cover property (p) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 4; n++) begin
      a = (n <= 2);
      d = (n == 1) ? 5 : 7;
      q = (n == 3) ? 5 : 6;
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
