module test;
  typedef struct { int id; int d []; } record_t;
  typedef union tagged { int Num; record_t Rec; } u_t;
  u_t u;
  record_t r;

  initial begin
    r.id = 3;
    r.d = '{1, 2};
    u = tagged Rec r;
    r.d[0] = 9;
    $display("Rec %0d size %0d first %0d", u.Rec.id, u.Rec.d.size(), u.Rec.d[0]);
  end
endmodule
