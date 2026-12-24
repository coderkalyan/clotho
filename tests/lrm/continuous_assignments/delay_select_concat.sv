// Ruling on 10.3.3: a target of one bit follows the scalar rule however it is written, so it
// goes to x after the smaller delay. A concatenation of several bits follows the vector rule
// as a whole, so 01 to 10 is one change after the rising delay.
module top;
  logic a;
  logic [1:0] b;
  wire [1:0] w;
  wire [0:0] o;
  wire s, p, q;
  assign #(10, 4) w[0] = a;
  assign #(10, 4) w[1:1] = a;
  assign #(10, 4) o = a;
  assign #(10, 4) {s} = a;
  assign #(10, 4) {p, q} = b;
  initial begin
    a = 1'b1; b = 2'b01;
    #100 a = 1'bx; b = 2'b10;
    #5;
    $display("+5  bit-select            %b", w[0]);
    $display("+5  one-bit part-select   %b", w[1]);
    $display("+5  one-bit vector        %b", o);
    $display("+5  concatenation of one  %b", s);
    $display("+5  concatenation of two  %b%b", p, q);
    #6 $display("+11 concatenation of two  %b%b", p, q);
  end
endmodule
