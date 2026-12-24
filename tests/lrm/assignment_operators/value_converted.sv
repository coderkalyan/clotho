// 11.3.6: each assignment yields its right-hand side cast to the type of its left-hand side.
module top;
  logic [15:0] a;
  logic [7:0] b;
  logic [11:0] c;
  initial begin
    a = (b = (c = 16'h1234));
    $display("a=%h b=%h c=%h", a, b, c);
  end
endmodule
