module test;
  typedef struct packed { int p; int q; } pair_t;
  pair_t s;

  initial begin
    s = '{1, 2};
    unique if (s matches '{.a, 2}) $display("first %0d", a);
    else if (s matches '{1, .a}) $display("second %0d", a);
    #1 $display("end");
  end
endmodule
