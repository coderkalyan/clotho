module test;
  typedef union tagged packed { void None; int Valid; } u_t;
  class holder;
    u_t v;
    int other = 4;
  endclass
  u_t t;
  u_t q [$];
  holder o;

  initial begin
    t = tagged Valid 1;
    q.push_back(t);
    q.push_back(t);
    q.push_back(t);
    q[1].Valid = 9;
    q[1].Valid += 1;
    $display("queue %0d %0d %0d", q[0].Valid, q[1].Valid, q[2].Valid);
    o = new;
    o.v = t;
    o.v.Valid = 5;
    o.v.Valid += 2;
    $display("property %0d other %0d", o.v.Valid, o.other);
  end
endmodule
