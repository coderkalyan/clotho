module top;
  logic [7:0] v1 [3:1];
  logic [7:0] v2 [3];
  wire [7:0] w [2:0];
  assign w = v1;
  initial begin
    v1 = '{8'h11, 8'h2x, 8'hzz};
    #1 v2 = w;
    $display("%h %h %h", v2[0], v2[1], v2[2]);
    v1[1] = 8'h33;
    #1 v2 = w;
    $display("%h %h %h", v2[0], v2[1], v2[2]);
    $finish;
  end
endmodule
