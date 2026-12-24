// 6.19.5.3, 6.19.5.4: N counts members from the current value and may wrap more than once.
// It is an int unsigned: -2 is 4294967294 steps, two more than a multiple of three.
module top;
  typedef enum {A, B = 4, C = 9} e_t;
  e_t v;
  int n;
  initial begin
    v = A;
    $display("literal, next: 2 gives %0d, 7 gives %0d", v.next(2), v.next(7));
    $display("literal, prev: 2 gives %0d, 5 gives %0d", v.prev(2), v.prev(5));
    v = B;
    $display("literal 0: %0d %0d", v.next(0), v.prev(0));
    for (int i = 0; i < 5; i++) $display("variable %0d: %0d %0d", i, v.next(i), v.prev(i));
    v = C;
    n = -2;
    $display("variable -2: %0d %0d", v.next(n), v.prev(n));
  end
endmodule
