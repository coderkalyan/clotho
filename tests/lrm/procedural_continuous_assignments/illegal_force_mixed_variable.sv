module top;
  logic a = 1'b0;
  logic [1:0] v;
  assign v[0] = a;
  initial begin
    v[1] = 1'b1;
    force v = 2'b01;
  end
endmodule
