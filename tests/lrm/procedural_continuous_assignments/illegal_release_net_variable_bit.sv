module top;
  int i = 0;
  wire [3:0] w;
  initial begin
    release w[i];
  end
endmodule
