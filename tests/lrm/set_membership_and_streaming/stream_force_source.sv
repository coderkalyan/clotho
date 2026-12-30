// 10.6, 11.4.14: a force from a stream stays in effect and is evaluated again when an operand changes.
module top;
  logic [15:0] v = 16'h1234;
  logic [15:0] r;
  initial begin
    force r = {<<8{v}};
    #1 $display("forced %h", r);
    v = 16'h5678;
    #1 $display("operand changed %h", r);
  end
endmodule
