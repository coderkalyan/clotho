// 6.5, 10.6.2: no element that m[i] can select has mixed assignments, although the array
// has one element assigned continuously and another procedurally.
module top;
  logic [7:0] m [2];
  int i = 1;
  assign m[0] = 8'h03;
  initial begin
    m[1] = 8'h10;
    #1 force m[i] = 8'hff;
    #1 $display("%h %h", m[0], m[1]);
  end
endmodule
