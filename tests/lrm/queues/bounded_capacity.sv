// 7.10.1: the right bound N is the last index, so the queue holds N+1 elements.
// 7.10: the bound is a positive constant expression; 1 is the lowest.
module top;
  localparam int COUNT = 4;
  int four[$:COUNT-1];
  int two[$:1];

  initial begin
    for (int i = 0; i < 4; i++) four.push_back(10 * i);
    $display("four %0d: %0d %0d %0d %0d", four.size(), four[0], four[1], four[2], four[3]);
    two.push_back(7);
    two.push_back(8);
    $display("two %0d: %0d %0d", two.size(), two[0], two[1]);
  end
endmodule
