// Assigning a whole struct or array variable to a member wakes the processes
// waiting on a part of it, in the same instance only.
typedef struct {
  int x;
  int y;
} s_t;

interface bus;
  s_t s = '{0, 0};
  int arr[2] = '{0, 0};
  int ns = 0, na = 0;
  always @(s.x) ns++;
  always @(arr[0]) na++;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v = b, w = a;
  s_t s;
  int arr[2];
  int ws = 0, wa = 0;

  initial forever @(w.s.x) ws++;
  initial forever @(w.arr[0]) wa++;

  task show(string step);
    $display("%s: struct a %0d w %0d b %0d", step, a.ns, ws, b.ns);
    $display("%s: array a %0d w %0d b %0d", step, a.na, wa, b.na);
  endtask

  initial begin
    s = '{1, 0};
    arr = '{1, 0};
    #1 v.s = s;
    v.arr = arr;
    #1 show("v written");
    a.s = s;
    a.arr = arr;
    #1 show("a written");
    s.x = 2;
    arr[0] = 2;
    w.s = s;
    w.arr = arr;
    #1 show("w written");
  end
endmodule
