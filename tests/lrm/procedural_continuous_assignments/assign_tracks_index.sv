// 10.6: the index and the selected element are both sources of the expression.
module top;
  logic [3:0] mem [0:1] = '{4'd3, 4'd4};
  int i = 0;
  logic [3:0] q;

  initial begin
    assign q = mem[i];
    #1 $display("start: %0d", q);
    i = 1;
    #1 $display("index changed: %0d", q);
    mem[1] = 4'd7;
    #1 $display("element changed: %0d", q);
  end
endmodule
