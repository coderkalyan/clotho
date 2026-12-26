// LRM 4.6 b), 9.4.2, 9.4.5, 15.5.1: each update of a variable is an event for the control of a
// waiting update, also when a process waits for another part of the variable.
interface I;
  logic [1:0] b = 0;
  int x = 0, n = 0;
  always @(posedge b[0]) n++;
  initial x <= @(posedge b[1]) 1;
endinterface

module two(input int k);
  logic [1:0] b = 0;
  int x = 0, n = 0;
  always @(posedge b[0]) n++;
  initial begin
    #1 x <= @(posedge b[1]) k;
    b[1] <= 1;
    b[1] <= 0;
    #(k) $display("instance %0d: %0d", k, x);
  end
endmodule

module top;
  two u1(1), u2(2);
  I i(), j();
  virtual I v;
  logic [1:0] b = 0, c = 0, d = 0;
  struct packed { logic valid; logic ready; } bus = 0;
  logic a = 0;
  logic m [3] = '{0, 0, 0};
  int x = 0, y = 0, z = 0, w = 0, r = 0, n = 0, got = 0;
  event e;

  always @(posedge b[0]) n++;
  always @(posedge c[0]) n++;
  always @(posedge d[0]) n++;
  always @(posedge m[0]) n++;
  always @(posedge bus.ready) n++;
  always @(e) got++;

  initial begin
    x <= @(posedge b[1]) 1;
    y <= repeat (2) @(posedge c[1]) 1;
    ->> @(posedge bus.valid) e;
    #4;
    b[1] <= #1 1;
    b[1] <= #1 0;
    c[1] <= 1;
    c[1] <= 0;
    c[1] <= 1;
    bus.valid <= 1;
    bus.valid <= 0;
    #2 $display("delayed %0d, counted %0d, event %0d", x, y, got);

    z <= @(posedge a) 1;
    z <= @(posedge d[1]) 2;
    w <= @(posedge m[1]) 1;
    w <= @(posedge m[2]) 2;
    d[1] <= 1;
    a <= 1;
    m[2] <= 1;
    m[1] <= 1;
    #1 $display("variable last %0d, first element last %0d", z, w);

    v = j;
    v.b[1] <= 1;
    v.b[1] <= 0;
    #1 $display("handle %0d %0d, others %0d", i.x, j.x, n + i.n + j.n);
  end
endmodule
