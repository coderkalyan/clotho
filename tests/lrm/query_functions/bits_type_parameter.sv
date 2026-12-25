// 20.6.2: $bits of a type parameter follows the type of each instance.
module sub #(parameter type T = int);
  localparam int W = $bits(T);
endmodule

module top;
  typedef struct {
    byte  a;
    logic b;
  } pair_t;
  sub           u0();
  sub #(byte)   u1();
  sub #(pair_t) u2();
  initial begin
    $display("default %0d", u0.W);
    $display("byte %0d", u1.W);
    $display("struct %0d", u2.W);
  end
endmodule
