// 23.3.3.2, 23.3.3.3: ports of different kinds connected to one another carry a
// value, z included, through every level, down and back up.
module leaf(input logic [7:0] i, output logic [7:0] o);
  always @(i) o = i + 8'h01;
endmodule

module mid(input wire [7:0] i, output wire [7:0] o);
  leaf l(i, o);
  wire [7:0] twice = o << 1;
endmodule

module outer(input var logic [7:0] i, output logic [7:0] o);
  mid m(i, o);
endmodule

module top;
  logic [7:0] i, o;
  outer u(i, o);

  initial begin
    #1 i = 8'h10;
    #1 $display("down %h %h %h", u.i, u.m.i, u.m.l.i);
    $display("up %h %h %h %h", u.m.l.o, u.m.o, u.o, o);
    $display("read halfway %h", u.m.twice);
    i = 8'hzz;
    #1 $display("down %h %h %h", u.i, u.m.i, u.m.l.i);
    $display("up %h %h %h %h", u.m.l.o, u.m.o, u.o, o);
  end
endmodule
