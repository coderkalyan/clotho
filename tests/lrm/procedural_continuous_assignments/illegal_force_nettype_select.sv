module top;
  nettype logic [3:0] nt;
  logic [3:0] a = 4'd5;
  nt n;
  assign n = a;
  initial begin
    force n[0] = 1'b0;
  end
endmodule
