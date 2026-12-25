// 9.2.2.2.1: the analysis of called functions copes with recursion.
module top;
  int base = 10, y;

  function automatic int sum(int n);
    if (n == 0) return base;
    return n + sum(n - 1);
  endfunction

  always_comb y = sum(3);

  initial begin
    #1 base = 20;
    #1 $display("base changed: y=%0d", y);
  end
endmodule
