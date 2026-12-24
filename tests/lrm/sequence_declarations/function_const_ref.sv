// 16.6: a function with a const ref argument is allowed.
module top;
  bit clk;
  bit a;
  int n;
  bit [1:4] ta = 4'b0110;

  function automatic bit same(const ref bit x);
    return x;
  endfunction

  cover property (@(posedge clk) same(a)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 4; n++) begin
      a = ta[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
