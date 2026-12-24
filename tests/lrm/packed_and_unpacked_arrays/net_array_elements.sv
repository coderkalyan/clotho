module top;
  wire [7:0] w [3];
  assign w[0] = 8'h11;
  assign w[2] = w[0] + 8'h01;
  initial begin
    #1;
    $display("%h %h %h", w[0], w[1], w[2]);
  end
endmodule
