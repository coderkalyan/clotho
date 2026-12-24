// A write to part of an aggregate, or to all of it, wakes the processes waiting
// on that part in the same instance only, by name or through a handle.
typedef struct {
  int x;
  string n;
} rec_t;

interface bus;
  rec_t s = '{0, ""};
  logic [7:0] mem[0:3] = '{0, 0, 0, 0};
  int ns = 0, nm = 0;
  always @(s.x) ns++;
  always @(mem[1]) nm++;
endinterface

module top;
  bus i0();
  bus i1();
  virtual bus w = i0;
  virtual bus v = i1;
  int ws = 0, wm = 0, vs = 0, vm = 0;

  initial
    fork
      forever @(w.s.x) ws++;
      forever @(w.mem[1]) wm++;
      forever @(v.s.x) vs++;
      forever @(v.mem[1]) vm++;
    join

  task show(string step);
    $display("%s: struct i0 %0d w %0d i1 %0d v %0d", step, i0.ns, ws, i1.ns, vs);
    $display("%s: array i0 %0d w %0d i1 %0d v %0d", step, i0.nm, wm, i1.nm, vm);
  endtask

  initial begin
    #1;
    v.s = '{1, "a"};
    v.mem[1] = 1;
    #1 show("v written");
    i0.s = '{1, "b"};
    i0.mem = '{0, 1, 0, 0};
    #1 show("i0 written");
    w.s.x = 2;
    w.mem = '{0, 2, 0, 0};
    #1 show("w written");
    $display("strings %s %s", i0.s.n, i1.s.n);
  end
endmodule
