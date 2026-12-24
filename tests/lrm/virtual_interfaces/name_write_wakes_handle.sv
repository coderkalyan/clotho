// Each kind of write by the name of an instance wakes a process that waits on the
// member through a handle. a is written twice and b once.
typedef struct {
  int x;
  int y;
} s_t;

interface bus;
  s_t s = '{0, 0};
  int arr[2] = '{0, 0};
  int m[4] = '{0, 0, 0, 0};
  int held = 0;
endinterface

module top;
  bus a();
  bus b();
  virtual bus w = a, v = b;
  int nw[4], nv[4];

  initial forever @(w.s.x) nw[0]++;
  initial forever @(w.arr[1]) nw[1]++;
  initial forever @(w.m[2]) nw[2]++;
  initial forever @(w.held) nw[3]++;

  initial forever @(v.s.x) nv[0]++;
  initial forever @(v.arr[1]) nv[1]++;
  initial forever @(v.m[2]) nv[2]++;
  initial forever @(v.held) nv[3]++;

  task write_a(int k);
    a.s = '{k, k};
    a.arr = '{0, k};
    a.m[2] <= k;
    a.held = #1 k;
  endtask

  task write_b(int k);
    b.s = '{k, k};
    b.arr = '{0, k};
    b.m[2] <= k;
    b.held = #1 k;
  endtask

  initial begin
    #1 write_b(1);
    #1 write_a(1);
    #1 write_a(2);
    #1;
    $display("whole struct %0d %0d", nw[0], nv[0]);
    $display("whole array %0d %0d", nw[1], nv[1]);
    $display("nonblocking element %0d %0d", nw[2], nv[2]);
    $display("delayed blocking %0d %0d", nw[3], nv[3]);
  end
endmodule
