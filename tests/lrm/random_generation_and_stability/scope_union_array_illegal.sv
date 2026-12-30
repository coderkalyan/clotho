// 18.12, 18.4: the elements of an array argument are random, and an unpacked union cannot be.
module top;
  typedef union { int a; int b; } u_t;
  u_t us[2];
  int ok;
  initial begin
    ok = std::randomize(us);
    $display("ok=%0d", ok);
  end
endmodule
