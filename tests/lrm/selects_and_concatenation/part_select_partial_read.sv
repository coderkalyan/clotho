// 11.5.1: a part-select partly out of range reads x for the bits outside and
// the stored value, in its place, for the bits inside.
module t;
  logic [7:0] d = 8'b1011_0010;
  logic [0:7] u = 8'b1011_0010;
  int         i;
  initial begin
    i = 6;
    $display("d above %b", d[i +: 4]);
    $display("u above %b", u[i +: 4]);
    i = -2;
    $display("d below %b", d[i +: 4]);
    $display("u below %b", u[i +: 4]);
  end
endmodule
