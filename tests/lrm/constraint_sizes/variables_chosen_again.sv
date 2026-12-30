// Only the size is kept from the first solve; n is chosen again with the elements.
// A call fails only for size 14, which forces n to 15, above every element. That is
// one of the 120 pairs. If n were kept, all 14 pairs with n = 15 and a size above 0
// would fail.
module top;
  class C;
    rand bit [3:0] a[], n;
    constraint sizes { a.size() < n; }
    constraint elements { foreach (a[i]) a[i] > n; }
  endclass

  C c;
  int fails, violations;

  // 100 failures are expected in 12000 calls, with a standard deviation of 10.
  initial begin
    c = new;
    repeat (12000) begin
      if (c.randomize() != 1) fails++;
      else begin
        if (c.a.size() >= c.n) violations++;
        for (int i = 0; i < c.a.size(); i++) if (c.a[i] <= c.n) violations++;
      end
    end
    $display("violations=%0d", violations);
    if (fails > 30 && fails < 170) $display("failures: ok");
    else $display("failures: %0d, not about 100", fails);
  end
endmodule
