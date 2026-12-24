// 11.5.1: the addresses of an indexed part-select are the base plus or minus
// an offset, not reduced to the width of the base, so they do not wrap round
// to the other end of the vector.
module t;
  logic [7:0] v = 8'b1011_0010;
  logic [2:0] i;
  initial begin
    i = 3'd6;
    $display("up %b", v[i +: 4]);
    i = 3'd1;
    $display("down %b", v[i -: 4]);
  end
endmodule
