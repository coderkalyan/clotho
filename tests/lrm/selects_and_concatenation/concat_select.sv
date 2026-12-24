// 11.4.12: a concatenation of n bits is selected from as a packed array with
// the range [n-1:0]. No select here reads the same when numbered from the left.
module t;
  logic [3:0] a = 4'b1010;
  logic [3:0] b = 4'b0011;
  int         i;
  initial begin
    $display("constant part %b", {a, b}[4:1]);
    $display("constant bit %b", {a, b}[2]);
    i = 2;
    $display("bit %b", {a, b}[i]);
    i = 4;
    $display("indexed %b", {a, b}[i +: 3]);
  end
endmodule
