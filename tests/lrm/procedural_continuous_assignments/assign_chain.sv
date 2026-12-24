// 10.6: a variable changed by an assign is a source of another assign and of an
// always_comb. The first source is a variable declared as an input port.
module child (input var logic [3:0] a);
  logic [3:0] b;
  logic [3:0] c;
  logic [3:0] d;

  always_comb d = c + 4'd1;

  initial begin
    assign b = a + 4'd1;
    assign c = b + 4'd1;
    #1 $display("start: %0d %0d %0d", b, c, d);
    #2 $display("a changed: %0d %0d %0d", b, c, d);
  end
endmodule

module top;
  logic [3:0] x = 4'd1;

  child u (.a(x));

  initial #2 x = 4'd5;
endmodule
