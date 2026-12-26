// 18.5.12, 11.4.3: a division by zero in one iteration is an evaluation error.
module t;
  class C; rand int a[3]; constraint k { foreach (a[i]) a[i] == 12 / i; } endclass
  C c; int ok;
  initial begin c = new; ok = c.randomize(); $display("returned %0d, a=%p", ok, c.a); end
endmodule
