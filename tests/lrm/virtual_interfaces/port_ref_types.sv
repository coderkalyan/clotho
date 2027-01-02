// 23.3.3.2, 6.22.2, 25.9: a ref port of any data type is the connected variable through a
// handle. The ranges of an unpacked array need not match the port's; elements correspond
// from left to left (7.6).
typedef struct {
  int x;
  logic [7:0] y;
} s_t;

class item;
  int v;
endclass

interface bus(ref s_t s, ref int a [0:2], ref string str, ref int q [$], ref int d [],
              ref int m [string], ref item h);
  int unused;
endinterface

module top;
  s_t s0 = '{1, 2}, s1 = '{3, 4};
  int a0 [2:0], a1 [5:7];
  string str0 = "p", str1 = "r";
  int q0 [$], q1 [$];
  int d0 [], d1 [];
  int m0 [string], m1 [string];
  item h0, h1;
  bus i0(s0, a0, str0, q0, d0, m0, h0);
  bus i1(s1, a1, str1, q1, d1, m1, h1);
  virtual bus v;

  task automatic use_bus(virtual bus h, int k);
    $display("load %0d %0d %0d %s %0d %0d %0d %0d", h.s.x, h.s.y, h.a[0], h.str, h.q[0], h.d[0],
             h.m["k"], h.h.v);
    h.s.x += 10;
    h.s.y <= 8'(20 + k);
    h.a[0] = 30 + k;
    h.a[2] <= 40 + k;
    h.str = {h.str, "q"};
    h.q.push_back(50 + k);
    h.d = new[3](h.d);
    h.d[2] = 60 + k;
    h.m["new"] = 70 + k;
    h.h.v += 1;
    #1 $display("sizes %0d %0d %0d %0d", h.str.len(), h.q.size(), h.d.size(), h.m.num());
  endtask

  initial begin
    a0 = '{5, 6, 7};
    a1 = '{8, 9, 10};
    q0 = '{11};
    q1 = '{12};
    d0 = '{13};
    d1 = '{14};
    m0["k"] = 15;
    m1["k"] = 16;
    h0 = new;
    h1 = new;
    h0.v = 17;
    h1.v = 18;
    use_bus(i0, 0);
    use_bus(i1, 1);
    $display("%0d %0d %0d %0d %0d %0d %s %0d %0d %0d %0d", s0.x, s0.y, a0[2], a0[1], a0[0], a0.sum(),
             str0, q0[1], d0[2], m0["new"], h0.v);
    $display("%0d %0d %0d %0d %0d %0d %s %0d %0d %0d %0d", s1.x, s1.y, a1[5], a1[6], a1[7], a1.sum(),
             str1, q1[1], d1[2], m1["new"], h1.v);
    v = i1;
    v.h = h0;
    v.q = '{21, 22};
    v.a = '{23, 24, 25};
    $display("%0d %0d %0d %0d %0d %0d", h1 == h0, q1.size(), q1[1], a1[5], a1[7], q0.size());
  end
endmodule
