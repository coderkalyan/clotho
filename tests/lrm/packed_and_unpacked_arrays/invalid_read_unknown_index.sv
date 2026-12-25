module top;
  logic [7:0] m [0:3] = '{8'h11, 8'h22, 8'h33, 8'h44};
  logic [1:0] k;
  initial begin
    k = 2'bxx;
    $display("%h", m[k]);
    k = 2'b0x;
    $display("%h", m[k]);
    k = 2'bz1;
    $display("%h", m[k]);
    k = 2'b01;
    $display("%h", m[k]);
  end
endmodule
