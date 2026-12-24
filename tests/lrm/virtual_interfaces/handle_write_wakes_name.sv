// Each kind of write through a handle wakes a process that waits on the member by
// the name of its instance. a is written twice and b once.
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
  int na[4], nb[4];

  initial forever @(a.s.x) na[0]++;
  initial forever @(a.arr[1]) na[1]++;
  initial forever @(a.m[2]) na[2]++;
  initial forever @(a.held) na[3]++;

  initial forever @(b.s.x) nb[0]++;
  initial forever @(b.arr[1]) nb[1]++;
  initial forever @(b.m[2]) nb[2]++;
  initial forever @(b.held) nb[3]++;

  task write(virtual bus h, int k);
    h.s = '{k, k};
    h.arr = '{0, k};
    h.m[2] <= k;
    h.held = #1 k;
  endtask

  initial begin
    #1 write(v, 1);
    #1 write(w, 1);
    #1 write(w, 2);
    #1;
    $display("whole struct %0d %0d", na[0], nb[0]);
    $display("whole array %0d %0d", na[1], nb[1]);
    $display("nonblocking element %0d %0d", na[2], nb[2]);
    $display("delayed blocking %0d %0d", na[3], nb[3]);
  end
endmodule
