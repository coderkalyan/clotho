module top;
  logic [7:0] a;
  logic [1:8] b;
  logic [0:1][3:0] c;
  initial begin
    a = 8'hc4;
    b = a;
    c = a;
    $display("b=%h b[1]=%b b[8]=%b", b, b[1], b[8]);
    $display("c=%h c[0]=%h c[1]=%h", c, c[0], c[1]);
    $finish;
  end
endmodule
