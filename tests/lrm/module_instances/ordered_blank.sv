// 23.3.2.1: a blank in an ordered list leaves its port unconnected and keeps its place, for
// an input and for an output.
module top;
  wire [7:0] n;
  show u1(8'h11, n, , 8'h33);
  show u2(8'h11, , 8'h22, 8'h33);
  initial begin
    #1;
    $display("blank input: a=%h b=%h c=%h", u1.a, u1.b, u1.c);
    $display("blank output: a=%h b=%h c=%h", u2.a, u2.b, u2.c);
  end
endmodule

module show(input wire [7:0] a, output wire [7:0] y, input wire [7:0] b, c);
  assign y = a;
endmodule
