// No number of bytes makes the destination 32 bits, so the cast is an error at compile time.
module top;
  typedef struct {byte a [$]; bit b;} dest_t;
  int a;
  dest_t b;
  initial begin
    b = dest_t'(a);
    $display("done");
  end
endmodule
