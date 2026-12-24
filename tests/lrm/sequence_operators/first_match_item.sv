// A match item inside first_match runs at the first match: v takes the value of d
// at tick 1, which is 11, although the operand also matches at tick 2. q is 11
// only at tick 3.
module top;
  bit clk, a, b;
  int d, q;
  int tick;

  property p;
    int v;
    @(posedge clk) first_match(a ##[1:3] b, v = d) ##2 (q == v);
  endproperty

  cover property (p) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 6; tick++) begin
      a = (tick == 0);
      b = (tick == 1 || tick == 2);
      d = 10 + tick;
      q = (tick == 3) ? 11 : 0;
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
