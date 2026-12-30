// 11.4.14.1, 6.24.3: an operand is converted at its own width, not at that of the assignment target.
module top;
  logic [7:0] a = 8'hFF;
  logic [7:0] b = 8'h02;
  logic [15:0] r;
  initial begin
    r = {>>{a + b}};
    $display("sum %h", r);
    r = {>>{a > b, 7'h01}};
    $display("comparison %h", r);
  end
endmodule
