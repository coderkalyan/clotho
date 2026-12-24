// 8.6: without a lifetime keyword a method is automatic. Its variables start
// afresh in each call and each level of a recursion has its own.
module top;
  class C;
    function int fresh();
      int n;
      n = n + 1;
      return n;
    endfunction
    function int factorial(int k);
      int below;
      if (k <= 1) return 1;
      below = factorial(k - 1);
      return k * below;
    endfunction
  endclass

  C c;
  int first, second;
  initial begin
    c = new;
    first = c.fresh();
    second = c.fresh();
    $display("fresh %0d %0d", first, second);
    $display("factorial %0d", c.factorial(5));
  end
endmodule
