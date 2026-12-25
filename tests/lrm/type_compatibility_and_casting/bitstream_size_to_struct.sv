// A 32-bit int cannot be cast to a 24-bit unpacked struct: no truncation is applied.
module top;
  typedef struct {bit [7:0] a; shortint b;} s_t;
  s_t s;
  int i;
  initial begin
    s = s_t'(i);
    $display("done");
  end
endmodule
