// 11.4.10: shifts of operands wider than a machine word move bits across any number
// of words, and shift out every bit from the width on.
module t;
  logic [99:0] digits = 100'h0123456789abcdef011223344;
  logic [99:0] top = 100'h8000000000000000000000000;
  logic signed [99:0] stop = 100'sh8000000000000000000000000;
  logic [199:0] first = '0;
  logic signed [199:0] last = '0;
  int counts[5] = '{0, 64, 128, 199, 200};
  task automatic show(input string op, input int n, input logic [199:0] v);
    int lowest = -1;
    for (int i = 199; i >= 0; i--)
      if (v[i]) lowest = i;
    $display("200 bits %s %0d: ones %0d, lowest %0d", op, n, $countones(v), lowest);
  endtask
  initial begin
    $display("digits << 36: %h", digits << 36);
    $display("top >> 67:    %h", top >> 67);
    $display("top >>> 67:   %h", stop >>> 67);
    first[0] = 1'b1;
    last[199] = 1'b1;
    for (int i = 0; i < 5; i++) show("<<", counts[i], first << counts[i]);
    for (int i = 0; i < 5; i++) show(">>>", counts[i], last >>> counts[i]);
  end
endmodule
