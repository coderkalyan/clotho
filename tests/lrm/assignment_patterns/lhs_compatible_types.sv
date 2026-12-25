// 10.9: a member on the left needs an assignment-compatible type of the same width, not the same
// type; its value is converted, here from x to 0 in a 2-state type and to signed.
module top;
  logic [7:0] v [2] = '{8'bxxxx0101, 8'hfe};
  bit [7:0] a;
  byte b;
  initial begin
    '{a, b} = v;
    $display("a=%h b=%0d", a, b);
  end
endmodule
