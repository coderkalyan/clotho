// 7.4.5, 7.4.6: a slice of a multidimensional packed array counts elements;
// both the base and the width of p[i +: 2] are in bytes here, not bits.
module t;
  logic [3:0][7:0] p = 32'h1122_3344;
  int              i = 2;
  initial begin
    $display("constant %h", p[1:0]);
    $display("indexed %h", p[i +: 2]);
    p[i +: 2] = 16'hABCD;
    $display("write %h", p);
  end
endmodule
