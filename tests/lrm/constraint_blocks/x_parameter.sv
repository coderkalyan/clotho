// 18.3: an x value in a parameter is an error of the constraint.
module t;
  localparam logic [3:0] P = 4'bx;
  class C; rand bit [3:0] a; constraint k { a == P; } endclass
  C c; int ok;
  initial begin c = new; ok = c.randomize(); $display("returned %0d, a=%0d", ok, c.a); end
endmodule
