// A concatenation on the left-hand side sizes the sum, so the carry is kept, for nets and
// for variables wider than 64 bits together.
module top;
  logic [3:0] a, b;
  logic ci;
  logic [63:0] x;
  wire [3:0] sum;
  wire co;
  logic [63:0] vsum;
  logic vco;
  assign {co, sum} = a + b + ci;
  assign {vco, vsum} = x + ci;
  initial begin
    a = 4'd15; b = 4'd15; ci = 1'b1; x = 64'hffff_ffff_ffff_ffff;
    #1 $display("net  co=%b sum=%b", co, sum);
    $display("var  co=%b sum=%h", vco, vsum);
    a = 4'd1; b = 4'd2; ci = 1'b0;
    #1 $display("net  co=%b sum=%b", co, sum);
    $display("var  co=%b sum=%h", vco, vsum);
  end
endmodule
