// 18.12, 18.4: an unpacked union is not a random variable.
module top;
  typedef union { int a; int b; } u_t;
  struct { u_t u; } s;
  int ok;
  initial begin
    ok = std::randomize(s.u);
    $display("ok=%0d", ok);
  end
endmodule
