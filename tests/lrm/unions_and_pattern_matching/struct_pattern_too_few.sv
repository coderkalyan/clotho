module test;
  typedef struct packed { int a; int b; int c; } triple_t;
  triple_t s = '{1, 2, 3};
  initial begin
    if (s matches '{1, .n}) $display("match");
  end
endmodule
