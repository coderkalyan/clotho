// 10.4.2, 10.3.2, 4.9.1: a nonblocking update of one array element wakes a continuous
// assignment that reads the element through a variable index.
module top;
  logic [7:0] mem [0:3];
  logic [1:0] a = 2;
  wire [7:0] q;

  assign q = mem[a];

  initial begin
    mem[2] = 8'd11;
    #1 $display("%0d", q);
    mem[2] <= 8'd55;
    #1 $display("%0d", q);
  end
endmodule
