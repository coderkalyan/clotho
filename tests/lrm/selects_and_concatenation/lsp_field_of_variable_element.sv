// 11.5.3, 9.2.2.2.1: a field of a variable element is not static, so the
// longest static prefix of arr[i].a is arr and any field of any element wakes
// the block.
module t;
  typedef struct {
    logic [7:0] a;
    logic [7:0] b;
  } pair_t;
  pair_t      arr [0:1];
  int         i = 0;
  logic [7:0] y;
  int         runs;
  int         prior;
  always_comb begin
    y = arr[i].a;
    runs = runs + 1;
  end
  initial begin
    #1 prior = runs;
    arr[1].b = 8'h01;
    #1 $display("arr[1].b %b", runs != prior);
  end
endmodule
