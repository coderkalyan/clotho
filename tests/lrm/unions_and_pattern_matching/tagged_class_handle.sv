module test;
  class box;
    int x;
  endclass
  typedef union tagged { int Num; box Obj; } u_t;
  u_t u;
  box o;

  initial begin
    o = new;
    o.x = 1;
    u = tagged Obj o;
    if (u matches tagged Obj .h) h.x = 7;
    $display("object %0d", o.x);
    u = tagged Num 5;
    $display("Num %0d", u.Num);
  end
endmodule
