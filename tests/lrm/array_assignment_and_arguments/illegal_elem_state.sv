module top;
  bit [7:0] a [2];
  logic [7:0] b [2];
  initial begin
    b = a;
  end
endmodule
