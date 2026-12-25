// Without a field width, %d uses as many columns as the largest value of the
// expression's width needs, and fills with spaces.
module top;
  logic        w1  = 1'b1;
  logic [2:0]  w3  = 3'd5;
  logic [3:0]  w4  = 4'd5;
  logic [9:0]  w10 = 10'd5;
  logic [11:0] w12 = 12'd10;
  logic [63:0] w64 = 64'd5;
  initial begin
    $display(":%d:", w1);
    $display(":%d:", w3);
    $display(":%d:", w4);
    $display(":%d:", w10);
    $display(":%d:", w12);
    $display(":%d:", w64);
  end
endmodule
