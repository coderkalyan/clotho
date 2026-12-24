// Two calls of a function have returned while their processes run. "captured":
// a process sees the last value of its own call's variable. "declared": a
// variable of the named fork keeps the value it was given on entry.
module m;
  class C;
    int id;
    function new(int i);
      id = i;
    endfunction
  endclass
  typedef struct { int n; string s; } pair_t;
  C c1 = new(1);
  C c2 = new(2);
  function automatic void t(int d, string s, real r, C c);
    pair_t p = '{d, s};
    int q[$] = '{d, 7};
    logic [99:0] w = {4'(d), 96'd0};
    fork : f
      automatic string fs = s;
      automatic real fr = r;
      automatic pair_t fp = p;
      automatic int fq[$] = q;
      automatic logic [99:0] fw = w;
      automatic C fc = c;
      begin
        #d;
        $display("%0d captured string: %s", $time, s);
        $display("%0d captured real: %0.1f", $time, r);
        $display("%0d captured struct: %0d %s", $time, p.n, p.s);
        $display("%0d captured queue: %0d", $time, q[0]);
        $display("%0d captured vector: %0d", $time, w[99:96]);
        $display("%0d captured handle: %0d", $time, c.id);
        $display("%0d declared string: %s", $time, fs);
        $display("%0d declared real: %0.1f", $time, fr);
        $display("%0d declared struct: %0d %s", $time, fp.n, fp.s);
        $display("%0d declared queue: %0d", $time, fq[0]);
        $display("%0d declared vector: %0d", $time, fw[99:96]);
        $display("%0d declared handle: %0d", $time, fc.id);
      end
    join_none
    s = "late";
    r = r + 10;
    p.s = "late";
    q[0] = q[0] + 10;
    w[99:96] = w[99:96] + 1;
    c = new(9);
  endfunction
  initial begin
    t(1, "one", 0.5, c1);
    t(2, "two", 1.5, c2);
  end
endmodule
