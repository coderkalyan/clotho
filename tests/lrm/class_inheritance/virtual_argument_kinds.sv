// 8.20, 13.5: a call through a base class handle converts, copies and references its
// arguments as the prototype says, also when the override runs.
module t;
  typedef int q_t [$];
  typedef struct {
    string s;
    int i;
  } rec_t;

  class Base;
    virtual function void f(real x, output string s, ref q_t q, inout rec_t r);
      s = "base";
    endfunction
  endclass

  class Derived extends Base;
    virtual function void f(real x, output string s, ref q_t q, inout rec_t r);
      s = $sformatf("%.1f", x / 2);
      q.push_back(q.size());
      r.i = r.i + 10;
    endfunction
  endclass

  initial begin
    Base b;
    Derived d;
    string s;
    q_t q;
    rec_t r;
    d = new;
    b = d;
    q.push_back(4);
    r.s = "kept";
    r.i = 1;
    b.f(3, s, q, r);
    $display("real in, string out: %s", s);
    $display("ref queue: size %0d elements %0d %0d", q.size(), q[0], q[1]);
    $display("inout struct: %s %0d", r.s, r.i);
  end
endmodule
