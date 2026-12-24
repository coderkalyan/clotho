// 8.23: a scoped static property can be read, assigned and passed to a subroutine.
class C;
  typedef struct { int a; int b; } pair_t;
  static int n = 5;
  static pair_t s;
  static int arr [3];
  static C inst;
  static int nb = 1;
  static bit [99:0] wide;
  static int q [$];
  static string str;
  int v;
endclass

module t;
  task automatic store(output int o);
    o = 42;
  endtask
  task automatic bump(ref int r);
    r = r + 1;
  endtask

  initial begin
    C::n = C::n + 1;
    $display("assign %0d", C::n);
    C::n++;
    $display("increment %0d", C::n);
    store(C::n);
    $display("output %0d", C::n);
    bump(C::n);
    $display("ref %0d", C::n);
    C::s.b = 8;
    $display("struct %0d %0d", C::s.a, C::s.b);
    C::arr[2] = 9;
    $display("array %0d %0d", C::arr[1], C::arr[2]);
    C::inst = new;
    C::inst.v = 10;
    $display("handle %0d", C::inst.v);
    C::wide[71:64] = 8'hA5;
    $display("part-select %0h", C::wide >> 64);
    C::q.push_back(11);
    C::q.push_back(12);
    $display("queue %0d %0d", C::q.size(), C::q[1]);
    C::str = "text";
    $display("string %s", C::str);
    C::nb <= 2;
    $display("nonblocking, before %0d", C::nb);
    #1 $display("nonblocking, after %0d", C::nb);
  end
endmodule
