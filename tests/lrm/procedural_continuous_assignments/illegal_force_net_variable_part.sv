module top;
  int i = 0;
  wire [3:0] w;
  initial begin
    force w[i +: 2] = 2'b11;
  end
endmodule
