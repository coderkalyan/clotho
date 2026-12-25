// 10.6.2: a variable whose halves have separate continuous assignments can be forced
// as a whole, and release reestablishes both.
module top;
  logic [1:0] a = 2'b01;
  logic [1:0] b = 2'b10;
  logic [3:0] v;

  assign v[1:0] = a;
  assign v[3:2] = b;

  initial begin
    #1 $display("driven: %b", v);
    force v = 4'b0110;
    #1 $display("forced: %b", v);
    release v;
    #1 $display("released: %b", v);
  end
endmodule
