// Two input ports may write one variable if no bit is written by both.
module split_in(a[7:4], a[3:0]);
  input [7:0] a;
  logic [7:0] a;
endmodule

module top;
  split_in i(4'ha, 4'h5);
  initial begin
    #1;
    $display("%h", i.a);
  end
endmodule
