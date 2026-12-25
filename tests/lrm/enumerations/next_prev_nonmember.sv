// 6.8, 6.19.5.3, 6.19.5.4: the default initial value is that of the base type, 0 for an int,
// member or not. next and prev return it from a value that is no member, whatever N is.
module top;
  typedef enum {A = 5, B = 6, C = 9} e_t;
  e_t v;
  int n;
  initial begin
    $display("initial %0d", v);
    v = e_t'(7);
    $display("no argument %0d %0d", v.next(), v.prev());
    n = 0;
    $display("zero %0d %0d", v.next(n), v.prev(n));
    n = 3;
    $display("three %0d %0d", v.next(n), v.prev(n));
  end
endmodule
