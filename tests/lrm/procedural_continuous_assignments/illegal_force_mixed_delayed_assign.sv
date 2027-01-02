// 10.6.2: v is assigned continuously, with a delay, in one bit and procedurally in another.
module top;
  logic a = 1'b0;
  logic [1:0] v;
  assign #1 v[0] = a;
  initial begin
    v[1] = 1'b1;
    force v = 2'b01; // illegal
  end
endmodule
