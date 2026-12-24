module test;
  typedef struct { bit [3:0] two; logic [3:0] four; } mixed_t;
  typedef struct { int a = 5; int b; } preset_t;
  union { mixed_t s; int i; } c;
  union { preset_t d; int i; } u;

  initial begin
    $display("members %b %b", c.s.two, c.s.four);
    $display("member default %0d %0d", u.d.a, u.d.b);
  end
endmodule
