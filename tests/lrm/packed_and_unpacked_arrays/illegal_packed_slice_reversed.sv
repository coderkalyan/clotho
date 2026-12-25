module top;
  logic [3:0][7:0] p;
  initial begin
    p = 32'h11223344;
    $display("%h", p[0:1]);
  end
endmodule
