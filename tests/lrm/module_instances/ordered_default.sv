// 23.3.2.1: an input port with a default value takes it when its place in an ordered
// list is blank or the list ends before it.
module top;
  show u(8'h11, , 8'h33);
  initial #1 $display("a=%h b=%h c=%h d=%h", u.a, u.b, u.c, u.d);
endmodule

module show(input wire [7:0] a, input wire [7:0] b = 8'hBB,
            input wire [7:0] c = 8'hCC, input wire [7:0] d = 8'hDD);
endmodule
