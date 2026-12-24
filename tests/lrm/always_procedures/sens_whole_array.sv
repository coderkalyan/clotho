// 9.2.2.2.1: reading a whole array puts its expansion, every element, in the list.
module top;
  int m [3];
  int n [3];

  always_comb n = m;

  initial begin
    #1 m[2] = 5;
    #1 $display("m[2] changed: n[2]=%0d", n[2]);
  end
endmodule
