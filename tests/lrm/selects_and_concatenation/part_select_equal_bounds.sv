// 11.5.1, 7.4.5: a part-select with equal bounds is legal and selects one bit.
// This is a ruling: 11.5.1 asks for a more significant first bound, but 7.4.5
// allows one bit and 11.4.12.1 calls a[P-1:0] legal for a P of 1.
module t;
  logic [7:0] d = 8'h08;
  logic [0:7] u = 8'h08;
  initial begin
    $display("descending %b", d[3:3]);
    $display("ascending %b", u[4:4]);
    d[0:0] = 1'b1;
    $display("write %b", d);
  end
endmodule
