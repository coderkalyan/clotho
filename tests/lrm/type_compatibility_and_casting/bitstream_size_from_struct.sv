// A 24-bit unpacked struct cannot be cast to a 32-bit int: no padding is applied.
module top;
  struct {bit [7:0] a; shortint b;} a;
  int b;
  initial begin
    b = int'(a);
    $display("done");
  end
endmodule
