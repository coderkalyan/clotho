// 6.12, 11.5.1: part-selects with integral bounds. Legal counterpart of
// real_part_select_bound and real_indexed_part_select_base.
module top;
  int         n;
  logic [7:0] v;
  initial begin
    n = 6;
    v = 8'b1010_0101;
    $display("bounds %b", v[2:0]);
    $display("indexed %b", v[n +: 2]);
  end
endmodule
