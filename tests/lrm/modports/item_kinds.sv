// 25.5, 23.3.3, 6.17: a modport can list variables of any data type, and the
// port keeps that type.
interface bus;
  typedef struct {
    int a;
    string s;
  } rec_t;
  rec_t r;
  logic [7:0] m [4];
  int q [$];
  real x;
  logic [99:0] w;
  event e;
  modport wr (output r, m, x, w, ref q, e);
  modport rd (input r, m, x, w, ref q, e);
endinterface

module writer (bus.wr p);
  int k = 2;
  initial begin
    #1 p.r.a = 8;
    p.r.s = "ab";
    p.m[k] = 8'h5a;
    p.x = 1.5;
    p.w = '0;
    p.w[71:60] = 12'habc;
    p.q.push_back(5);
    -> p.e;
  end
endmodule

module reader (bus.rd p);
  initial begin
    @(p.e);
    #1 $display("struct: a=%0d s=%s", p.r.a, p.r.s);
    $display("array: m[2]=%h", p.m[2]);
    $display("queue: size=%0d q[0]=%0d", p.q.size(), p.q[0]);
    $display("real: %0.1f", p.x);
    $display("wide: %h", p.w);
  end
endmodule

module top;
  bus b();
  writer w(.p(b));
  reader r(.p(b));
endmodule
