// 10.6.2: a gate with a delay drives one bit of v and a procedure writes the other. The
// release is illegal although nothing forces v.
module top;
  logic a = 1'b0;
  logic [1:0] v;
  buf #2 g (v[0], a);
  initial begin
    v[1] = 1'b1;
    release v; // illegal
  end
endmodule
