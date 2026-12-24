// Nonblocking assignment through a class property to each kind of member.
typedef struct {
  int a;
  int b;
  logic [7:0] c;
} rec_t;

interface bus;
  logic clk = 0;
  logic [15:0] v = 0;
  logic [99:0] w = 0;
  real r = 0.0;
  string s = "";
  logic [7:0] m[4] = '{0, 0, 0, 0};
  int q[$];
  rec_t u = '{0, 0, 0};
  rec_t x = '{0, 0, 0};
  rec_t ua[2] = '{'{0, 0, 0}, '{0, 0, 0}};
  int hu = 0, hx = 0;
  always @(u.b) hu++;
  always @(x.b) hx++;
endinterface

class agent;
  virtual bus b;
  logic [15:0] seen;

  task run(int k);
    forever begin
      put(k);
      k += 2;
      @(posedge b.clk);
    end
  endtask

  task put(int k);
    rec_t t;
    int src[$];
    t = '{k, k + 1, 8'h5a};
    src = '{k, k};
    b.v[0] <= 1;
    b.v[11:8] <= k;
    b.w[71:64] <= k;
    b.r <= k + 0.5;
    b.s <= $sformatf("s%0d", k);
    b.m[2] <= k;
    b.u <= t;
    b.x.b <= k;
    b.ua[1].c <= k;
    b.q <= src;
    seen = b.v;
  endtask
endclass

module top;
  bus i0();
  bus i1();
  virtual bus va[2] = '{i0, i1};
  agent o0, o1;
  int one[$] = '{1};

  task show();
    $display("at %0d", $time);
    $display("read back %h %h", o0.seen, o1.seen);
    $display("bits %h %h", i0.v, i1.v);
    $display("wide %h %h", i0.w, i1.w);
    $display("real %0.1f %0.1f", i0.r, i1.r);
    $display("string %s %s", i0.s, i1.s);
    $display("array element %h %h", i0.m[2], i1.m[2]);
    $display("struct %0d %0d %h, %0d %0d %h", i0.u.a, i0.u.b, i0.u.c, i1.u.a, i1.u.b, i1.u.c);
    $display("struct member %0d %0d", i0.x.b, i1.x.b);
    $display("struct in array %h %h", i0.ua[1].c, i1.ua[1].c);
    $display("queue %0d %0d, %0d %0d", i0.q.size(), i0.q[0], i1.q.size(), i1.q[0]);
    $display("struct events %0d %0d", i0.hu, i1.hu);
    $display("member events %0d %0d", i0.hx, i1.hx);
  endtask

  initial begin
    o0 = new;
    o1 = new;
    o0.b = i0;
    o1.b = i1;
    fork
      o0.run(3);
      o1.run(4);
    join_none
    #1 show();
    #1;
    i0.clk = 1;
    i1.clk = 1;
    #1 show();
    foreach (va[i]) begin
      va[i].ua[0].a <= 7 + i;
      va[i].q <= one;
    end
    #1;
    $display("indexed struct %0d %0d", i0.ua[0].a, i1.ua[0].a);
    $display("indexed queue %0d %0d", i0.q.size(), i1.q.size());
  end
endmodule
