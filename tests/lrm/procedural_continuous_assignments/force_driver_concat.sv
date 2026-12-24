// 10.6.2, 6.5, 23.3.3.2: a force on one variable of a driven concatenation overrides only
// its part. A force on a whole variable overrides the output ports that each drive a
// part-select of it.
module child (output logic [1:0] y, input logic [1:0] i);
  assign y = i;
endmodule

module top;
  logic [1:0] a = 2'b00;
  logic v1;
  logic v0;
  logic c1;
  logic c0;
  logic [3:0] sel;

  child u (.y({v1, v0}), .i(a));
  assign {c1, c0} = a;
  child lo (.y(sel[1:0]), .i(a));
  child hi (.y(sel[3:2]), .i(a));

  task show(input string label);
    $display("%s: port %b%b, assignment %b%b, part-selects %b", label, v1, v0, c1, c0, sel);
  endtask

  initial begin
    #1 force v1 = 1'b1;
    force c1 = 1'b1;
    force sel = 4'b1010;
    #1 a = 2'b01;
    #1 show("driver changed while forced");
    release v1;
    release c1;
    release sel;
    #1 show("released");
    a = 2'b10;
    #1 show("driver changed");
  end
endmodule
