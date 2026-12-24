`timescale 1ns/1ns
// Signals of many types are sampled whole, with the default skew and with a skew that needs
// older values. Each line has the 1step sample, then the #3 sample.
module top;
  typedef enum { E0, E1, E2, E3, E4, E5, E6 } code_t;
  typedef struct { int id; string name; } record_t;
  typedef struct packed { logic [3:0] hi; logic [3:0] lo; } pair_t;

  bit clk = 0;
  real r;
  string s;
  code_t e;
  int m[2];
  record_t u;
  pair_t p;
  logic [129:0] big;
  logic [3:0] drv;
  wire [3:0] w;
  logic signed [1:4] v;

  assign w = drv;

  clocking near @(posedge clk);
    input r, s, e, m, u, p, big, w, v;
  endclocking

  clocking far @(posedge clk);
    default input #3;
    input r, s, e, m, u, p, big, w, v;
  endclocking

  task set(input int n);
    r = n + 0.5;
    s = $sformatf("text%0d", n);
    e = code_t'(n);
    m = '{n, 10 * n};
    u = '{n, $sformatf("name%0d", n)};
    p = '{4'(n), 4'(n + 8)};
    big = {2'bxz, 4'(n), 120'd0, 4'(n)};
    drv = {1'bz, 3'(n)};
    v = 4'(-n);
  endtask

  task show;
    $display("time %0d", $time);
    $display("real %.1f %.1f", near.r, far.r);
    $display("string %s %s", near.s, far.s);
    $display("enum %s %s", near.e.name(), far.e.name());
    $display("array %0d:%0d %0d:%0d", near.m[0], near.m[1], far.m[0], far.m[1]);
    $display("struct %0d:%s %0d:%s", near.u.id, near.u.name, far.u.id, far.u.name);
    $display("packed struct %0d:%0d %0d:%0d", near.p.hi, near.p.lo, far.p.hi, far.p.lo);
    $display("wide %b:%0d:%0d %b:%0d:%0d",
             near.big[129:128], near.big[127:124], near.big[3:0],
             far.big[129:128], far.big[127:124], far.big[3:0]);
    $display("net %b %b", near.w, far.w);
    $display("vector %0d:%b%b %0d:%b%b", near.v, near.v[1], near.v[4],
             far.v, far.v[1], far.v[4]);
  endtask

  initial begin
    #5 set(1);
    #3 set(2);
    #2 set(3); clk = 1;
    #1 show();
    #9 clk = 0;
    #5 set(4);
    #3 set(5);
    #2 set(6); clk = 1;
    #1 show();
  end
endmodule
