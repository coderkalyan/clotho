// 11.5.1: the bounds of a concatenation are those of its own bits; a select
// outside them reads x.
module t;
  logic [3:0] a = 4'b1010;
  logic [3:0] b = 4'b0011;
  int         i;
  initial begin
    i = 8;
    $display("bit %b", {a, b}[i]);
    i = 6;
    $display("part %b", {a, b}[i +: 4]);
  end
endmodule
