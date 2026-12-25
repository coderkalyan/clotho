// 7.12.3, 11.4.8: and(), or() and xor() treat x and z bit by bit, by the operators' tables.
module top;
  logic [3:0] a[] = '{4'bx01z, 4'b0101};
  logic [3:0] y;
  initial begin
    y = a.and();
    $display("and %b", y);
    y = a.or();
    $display("or %b", y);
    y = a.xor();
    $display("xor %b", y);
  end
endmodule
