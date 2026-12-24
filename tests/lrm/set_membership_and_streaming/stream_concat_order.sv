// 11.4.14.1: operands are appended left to right, each with its own width.
module top;
  logic [7:0] a = 8'h12;
  bit [3:0] b = 4'h3;
  logic [11:0] c = 12'h456;
  logic [3:0] f = 4'hF;
  logic [3:0] one = 4'h1;
  logic [23:0] r;
  logic [7:0] s;
  initial begin
    r = {>>{a, b, c}};
    $display("variables %h", r);
    s = {>>{f + one, one}};
    $display("4-bit sum %h", s);
  end
endmodule
