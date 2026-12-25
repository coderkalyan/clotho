// 20.9: $countones, $onehot, $onehot0 and $isunknown follow from the counts of 1
// bits and of x and z bits; x and z bits are not 1 bits and do not make a
// result unknown, and a 2-state operand has none.
module top;
  logic [3:0] v;
  bit [15:0] two;
  task show(input logic [3:0] value);
    v = value;
    $display("%b ones %0d onehot %b onehot0 %b isunknown %b", v, $countones(v), $onehot(v), $onehot0(v), $isunknown(v));
  endtask
  initial begin
    show(4'b0000);
    show(4'b0100);
    show(4'b0110);
    show(4'b0111);
    show(4'b1x0z);
    show(4'bxxxx);
    show(4'b00z0);
    show(4'b11x0);
    two = 16'haaaa;
    $display("2-state isunknown %b count %0d", $isunknown(two), $countbits(two, 'x, 'z));
  end
endmodule
