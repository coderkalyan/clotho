// $cast to an enum compares the value before any conversion to the base type, x bits included.
module top;
  typedef enum logic [1:0] {IDLE = 2'b00, UNK = 2'bxx} four_t;
  typedef enum bit [1:0] {A, B} two_t;
  four_t f;
  two_t t;
  int ok;
  initial begin
    f = IDLE;
    ok = $cast(f, 2'bxx);
    $display("x member %0d %b", ok, f);
    f = IDLE;
    ok = $cast(f, 2'b0x);
    $display("partly x %0d %b", ok, f);
    ok = $cast(f, 2'b01);
    $display("known %0d %b", ok, f);
    t = A;
    ok = $cast(t, 5);
    $display("too wide %0d %0d", ok, t);
    t = B;
    ok = $cast(t, 1'bx);
    $display("x to 2-state %0d %0d", ok, t);
  end
endmodule
