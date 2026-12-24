// 24.3: the end of a program's initial procedures terminates only their threads;
// its continuous assignments stay active.
module top;
  logic [7:0] i = 1;
  wire [7:0] o;
  p1 u1(o, i);
  initial begin
    #10 i = 5;
    #5 $display("o=%0d", o);
  end
endmodule

program p1(output wire [7:0] o, input wire [7:0] i);
  assign o = i + 1;
  initial #1;
endprogram

program p2;
  initial #20;
endprogram
