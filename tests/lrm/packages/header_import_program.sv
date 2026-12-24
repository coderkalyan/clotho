// 26.4: a program header takes imports for its parameters, ports and body.
package p;
  parameter int SIZE = 6;
  typedef logic [3:0] nibble_t;
endpackage

program show import p::*; #(parameter int DEPTH = SIZE) (input nibble_t i);
  nibble_t copy;
  initial begin
    #1 copy = i;
    $display("depth %0d, copy %0d", DEPTH, copy);
  end
endprogram

module top;
  logic [3:0] i = 4'd9;
  show s(.i(i));
endmodule
