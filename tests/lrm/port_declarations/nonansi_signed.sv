// If either the port declaration or the net or variable declaration is signed,
// both are. >>> fills with the sign bit only when its operand is signed.
module test(a, b, c, d, e, f, g, h);
  input [7:0] a;
  input [7:0] b;
  input signed [7:0] c;
  input signed [7:0] d;
  output [7:0] e;
  output [7:0] f;
  output signed [7:0] g;
  output signed [7:0] h;

  wire signed [7:0] b;
  wire [7:0] c;
  logic signed [7:0] f;
  logic [7:0] g;

  assign e = 8'h80;
  assign h = 8'h80;
  initial begin
    f = 8'h80;
    g = 8'h80;
    #1;
    $display("a neither          %h", a >>> 4);
    $display("b net signed       %h", b >>> 4);
    $display("c port signed      %h", c >>> 4);
    $display("d port, no net     %h", d >>> 4);
    $display("e neither          %h", e >>> 4);
    $display("f variable signed  %h", f >>> 4);
    $display("g port signed      %h", g >>> 4);
    $display("h port, no net     %h", h >>> 4);
  end
endmodule

module top;
  wire [7:0] v = 8'h80;
  test u(v, v, v, v, , , , );
endmodule
