// $cast checks and assigns an enum that is part of something, touches nothing beside it, and
// evaluates the index of its target once.
module top;
  typedef enum bit [3:0] {A = 1, B = 5} e_t;
  typedef struct packed {bit [3:0] left; e_t e; bit [3:0] right;} s_t;
  class C;
    e_t e0 = A;
    e_t e1 = A;
    e_t e2 = A;
  endclass
  e_t arr [3];
  e_t q [$];
  s_t s;
  C o;
  int ok;
  int calls = 0;
  function int middle();
    calls++;
    return 1;
  endfunction
  initial begin
    arr = '{A, A, A};
    ok = $cast(arr[middle()], 5);
    $display("array member %0d: %0d %0d %0d", ok, arr[0], arr[1], arr[2]);
    ok = $cast(arr[middle()], 9);
    $display("array outside %0d: %0d %0d %0d", ok, arr[0], arr[1], arr[2]);
    $display("array calls %0d", calls);
    calls = 0;
    q = '{A, A, A};
    ok = $cast(q[middle()], 5);
    $display("queue member %0d: %0d %0d %0d", ok, q[0], q[1], q[2]);
    ok = $cast(q[middle()], 9);
    $display("queue outside %0d: %0d %0d %0d", ok, q[0], q[1], q[2]);
    $display("queue calls %0d", calls);
    s.left = 4'hF;
    s.e = A;
    s.right = 4'hF;
    ok = $cast(s.e, 5);
    $display("struct member %0d: %h", ok, s);
    ok = $cast(s.e, 9);
    $display("struct outside %0d: %h", ok, s);
    o = new;
    ok = $cast(o.e1, 5);
    $display("property member %0d: %0d %0d %0d", ok, o.e0, o.e1, o.e2);
    ok = $cast(o.e1, 9);
    $display("property outside %0d: %0d %0d %0d", ok, o.e0, o.e1, o.e2);
  end
endmodule
