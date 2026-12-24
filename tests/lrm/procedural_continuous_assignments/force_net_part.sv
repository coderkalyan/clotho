// 10.6.2, 11.5.1: a constant part-select of a vector net can be forced. An indexed
// part-select with a constant base is one.
module top;
  logic [2:0] x = 3'b101;
  logic [7:0] d = 8'b0000_0000;
  wire [7:0] w;

  assign w = d;

  initial begin
    #1 force w[6 -: 3] = x;
    #1 $display("forced: %b", w);
    x = 3'b010;
    #1 $display("x changed: %b", w);
    d = 8'b1111_1111;
    #1 $display("driver changed: %b", w);
    release w[6:4];
    #1 $display("released: %b", w);
  end
endmodule
