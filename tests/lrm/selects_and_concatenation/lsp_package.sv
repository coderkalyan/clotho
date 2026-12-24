// 11.5.3, 9.2.2.2.1: a package reference is a static prefix, so that of
// store::m[1][i] is store::m[1].
package store;
  logic [7:0] m [0:1][0:1];
endpackage

module t;
  int         i = 0;
  logic [7:0] y;
  int         runs;
  int         prior;
  always_comb begin
    y = store::m[1][i];
    runs = runs + 1;
  end
  initial begin
    #1 prior = runs;
    store::m[1][1] = 8'h01;
    #1 $display("m[1][1] %b", runs != prior);
    prior = runs;
    store::m[0][0] = 8'h02;
    #1 $display("m[0][0] %b", runs != prior);
  end
endmodule
