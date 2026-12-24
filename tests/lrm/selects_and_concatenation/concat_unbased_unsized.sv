// 5.7.1, 11.6.1 (Table 11-21), A.8.4: an operand of a concatenation is
// self-determined, where '0, '1, 'x and 'z are one bit wide. That the ban of
// 11.4.12 on unsized constant numbers does not reach them is a ruling: the
// grammar does not class them as numbers.
module t;
  initial $display("%b", {'1, 2'b00, '0, 'x, 'z, '1});
endmodule
