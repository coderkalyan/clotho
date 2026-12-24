// 25.3.2, 6.18, 23.7: members of every kind are read, written and selected through a port.
interface bus;
  typedef struct {
    int a;
    string s;
  } rec_t;
  rec_t r;
  logic [7:0] m [4];
  int q[$];
  real x;
  logic [99:0] w;
endinterface

module writer(bus p);
  typedef p.rec_t my_rec_t;
  my_rec_t t;
  int k = 2;
  initial begin
    #1 t = '{7, "ab"};
    p.r = t;
    p.r.a = p.r.a + 1;
    p.m[k] = 8'h5a;
    p.m[k][7:4] = 4'h3;
    p.q.push_back(5);
    p.q.push_back(6);
    p.x = 1.5;
    p.w = '0;
    p.w[71:60] = 12'habc;
  end
endmodule

module waiter(bus p);
  initial begin
    wait (p.q.size() == 2);
    $display("queue size awaited until %0d", $time);
  end
endmodule

module top;
  bus i();
  writer a(.p(i));
  waiter b(.p(i));
  initial begin
    #2 $display("struct: a=%0d s=%s", i.r.a, i.r.s);
    $display("array: m[2]=%h", i.m[2]);
    $display("queue: size=%0d q[1]=%0d", i.q.size(), i.q[1]);
    $display("real: x=%g", i.x);
    $display("wide: w=%h", i.w);
  end
endmodule
