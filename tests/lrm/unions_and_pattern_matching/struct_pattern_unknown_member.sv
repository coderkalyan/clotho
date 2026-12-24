module test;
  typedef struct packed { int p; int q; } pair_t;
  pair_t s = '{1, 2};
  initial begin
    if (s matches '{p:.a, bogus:.b}) $display("match");
  end
endmodule
