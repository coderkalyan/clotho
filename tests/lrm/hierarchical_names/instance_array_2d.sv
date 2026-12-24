// 23.6: a name in a path takes one select for each dimension of the instance array.
module leaf(input logic [3:0] id);
endmodule

module top;
  wire [15:0] ids = 16'habcd;

  leaf u[0:1][1:2](ids);

  initial begin
    #1;
    $display("u[0][1] %h", u[0][1].id);
    $display("u[0][2] %h", u[0][2].id);
    $display("u[1][1] %h", u[1][1].id);
    $display("u[1][2] %h", u[1][2].id);
  end
endmodule
