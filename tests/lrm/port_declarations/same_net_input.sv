// Two input ports on one internal net both drive it, and its net type resolves them,
// also when they change.
module same_wire(a, a);
  input a;
endmodule

module same_wand(a, a);
  input a;
  wand a;
endmodule

module top;
  logic x, y;
  same_wire u1(x, y);
  same_wand u2(x, y);
  task try(input logic first, input logic second);
    x = first;
    y = second;
    #1;
    $display("%b %b: wire %b wand %b", first, second, u1.a, u2.a);
  endtask
  initial begin
    try(1'b1, 1'bz);
    try(1'bz, 1'b0);
    try(1'b0, 1'b1);
    try(1'b1, 1'b0);
    try(1'b1, 1'b1);
  end
endmodule
