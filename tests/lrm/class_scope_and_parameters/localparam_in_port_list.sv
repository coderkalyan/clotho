// 8.25, 23.10.2.1: a local parameter in the parameter port list of a class takes no
// place in an ordered override list.
class L #(int A = 1, localparam int B = A * 2, parameter int C = 3);
endclass

module t;
  initial $display("%0d %0d %0d", L#(5, 6)::A, L#(5, 6)::B, L#(5, 6)::C);
endmodule
