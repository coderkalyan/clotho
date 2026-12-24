// 10.6.2: when released, a net is immediately assigned the value determined by its
// drivers, so the next statement reads it. The net type decides that value.
module top;
  logic [3:0] a = 4'd5;
  logic [1:0] b = 2'b00;
  logic zero = 1'b0;
  logic one = 1'b1;
  wire [3:0] one_driver;
  wire [1:0] two_bits;
  wire two_drivers;
  wand wired_and;
  wire [3:0] undriven;
  tri1 pulled;

  assign one_driver = a;
  assign two_bits = b;
  assign two_drivers = zero;
  assign two_drivers = one;
  assign wired_and = zero;
  assign wired_and = one;

  initial begin
    #2 force one_driver = 4'd9;
    force two_bits[0] = 1'b1;
    force two_bits[1] = 1'b1;
    force two_drivers = 1'b1;
    force wired_and = 1'b1;
    force undriven = 4'b1010;
    force pulled = 1'b0;
    #1 release one_driver;
    $display("one driver: %0d", one_driver);
    release two_bits[0];
    $display("bit 0, bit 1 still forced: %b", two_bits);
    release two_drivers;
    $display("two drivers in conflict: %b", two_drivers);
    release wired_and;
    $display("the same on a wand: %b", wired_and);
    release undriven;
    $display("no driver: %b", undriven);
    release pulled;
    $display("tri1 with no driver: %b", pulled);
  end
endmodule
