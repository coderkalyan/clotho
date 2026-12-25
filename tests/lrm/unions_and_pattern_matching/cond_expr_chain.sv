module test;
  typedef union tagged packed { int A; int B; void C; } u_t;
  u_t v;
  int r;

  task show;
    r = v matches tagged A .x &&& x > 0 ? x
      : v matches tagged B .x ? x + 100
      : -1;
    $display("%0d", r);
  endtask

  initial begin
    v = tagged A 5;
    show;
    v = tagged A 0;
    show;
    v = tagged B 7;
    show;
    v = tagged C;
    show;
  end
endmodule
