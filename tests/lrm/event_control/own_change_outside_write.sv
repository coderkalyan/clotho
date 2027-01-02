// LRM 4.9.3, 9.4.2. A variable a process writes and waits on is also written from outside.
interface holder;
  int v;
endinterface

module top;
  int m, s;
  (* maybe_unused *) int code;
  holder i();
  virtual holder vi;
  class Base;
    virtual function void set(); endfunction
  endclass
  class Setter extends Base;
    virtual function void set(); m = 4; endfunction
  endclass
  Base h;
  import "DPI-C" function real frexp(input real x, output int e);
  int r, k, d, ok;
  (* maybe_unused *) real frac;
  class Mark;
    function new(); k = 4; endfunction
  endclass
  (* maybe_unused *) Mark mark;

  always @(m) m = m | 1;
  always @(s) s = s | 1;
  always @(i.v) i.v = i.v | 1;
  always @(r) r = r | 1;
  always @(k) k = k | 1;
  always @(d) d = d | 1;

  initial begin
    Setter c;
    c = new;
    h = c;
    vi = i;
    #1 h.set();
    code = $sscanf("4", "%d", s);
    vi.v = 4;
    ok = std::randomize(r) with { r == 4; };
    mark = new;
    frac = frexp(8.0, d);
    #1 $display("virtual method: %0d", m);
    $display("scan: %0d", s);
    $display("virtual interface: %0d", i.v);
    $display("randomize: %0d %0d", ok, r);
    $display("constructor: %0d", k);
    $display("DPI output: %0d", d);
  end
endmodule
