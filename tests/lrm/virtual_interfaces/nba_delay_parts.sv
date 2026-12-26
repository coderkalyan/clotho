// LRM 25.9, 9.4.5, 10.4.2: a delayed update through a handle changes a part of a member of the
// instance that the handle referred to when the statement executed, and wakes what waits for it.
interface I;
  typedef struct { int p; int q; } pair;
  int  s[4];
  pair t;
endinterface

module top;
  I i1(), i2();
  virtual I v;
  int s1, s2, t1, t2;
  always @(i1.s[1]) s1++;
  always @(i2.s[1]) s2++;
  always @(i1.t.p) t1++;
  always @(i2.t.p) t2++;

  initial begin
    #1;
    {s1, s2, t1, t2} = 0;
    v = i2;
    v.s[1] <= #1 6;
    v.t.p  <= #1 7;
    v = i1;
    #2 $display("%0d %0d %0d %0d", s1, s2, t1, t2);
    $display("%0d %0d %0d %0d", i1.s[1], i2.s[1], i1.t.p, i2.t.p);
  end
endmodule
