// 18.5.7.1, 18.5.12: an index outside a parameter array is an evaluation error.
module t;
  localparam int L[3] = '{1, 2, 3};
  class C; rand int a[3]; constraint k { foreach (a[i]) a[i] == L[i+1]; } endclass
  C c; int ok;
  initial begin c = new; ok = c.randomize(); $display("returned %0d, a=%p", ok, c.a); end
endmodule
