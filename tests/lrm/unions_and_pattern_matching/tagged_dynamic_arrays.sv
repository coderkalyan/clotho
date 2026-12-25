module test;
  typedef union tagged { int Dyn []; int Que [$]; } u_t;
  u_t a, b;
  int d [] = '{1, 2, 3};
  int q [$] = '{4, 5};

  initial begin
    a = tagged Dyn d;
    b = a;
    a.Dyn[2] = 30;
    $display("Dyn a %0d b %0d of %0d", a.Dyn[2], b.Dyn[2], b.Dyn.size());
    a = tagged Que q;
    b = a;
    a.Que.push_back(6);
    $display("Que a %0d b %0d first %0d", a.Que.size(), b.Que.size(), b.Que[0]);
  end
endmodule
