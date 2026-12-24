// A.8.5, footnote 52: a streaming concatenation can be the target of a plain =.
module top;
  logic [7:0] a, b;
  logic [15:0] w;
  initial begin
    a = 0;
    b = 0;
    w = 16'h1234;
    {>>{a, b}} = w;
    $display("a=%h b=%h", a, b);
  end
endmodule
