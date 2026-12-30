// 18.12, 7.3: an unpacked union holds one member at a time, so a call cannot give valid values to
// two of its members.
module top;
  typedef union { int a; int b; } u_t;
  u_t u;
  int ok;
  initial begin
    ok = std::randomize(u.a, u.b);
    $display("ok=%0d", ok);
  end
endmodule
