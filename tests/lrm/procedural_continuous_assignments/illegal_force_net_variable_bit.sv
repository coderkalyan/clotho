module top;
  int i = 0;
  wire [3:0] w;
  initial begin
    force w[i] = 1'b1;
  end
endmodule
