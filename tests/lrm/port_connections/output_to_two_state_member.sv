// 23.3.3, 10.7: an output is assigned to the variable connected to it as by a continuous
// assignment, here a 2-state member of a structure that also has a 4-state one.
module source(input logic [3:0] i, output logic [3:0] o);
  assign o = i;
endmodule
module t;
  struct packed { logic [3:0] a; bit [3:0] b; } s;
  logic [3:0] i = 4'b10xz;
  source u(.i, .o(s.b));
  initial begin
    #1 $display("%b", s.b);
    i = 4'h6;
    #1 $display("%b", s.b);
  end
endmodule
