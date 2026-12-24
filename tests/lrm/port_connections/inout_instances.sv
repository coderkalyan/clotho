// 23.3.3, 6.6.1: the nets a module passes from its own inout port to a child belong
// to each instance. Two instances join only if the nets outside are the same.
module leaf(inout wire [7:0] io, input [7:0] v, input en);
  assign io = en ? v : 8'hzz;
endmodule

module mid(inout wire [7:0] io, input [7:0] v, input en);
  leaf l(.io(io), .v(v), .en(en));
endmodule

module top;
  logic e0 = 1'b1, e1 = 1'b0, e2 = 1'b1;
  wire [7:0] w0, w1;
  mid m0(.io(w0), .v(8'h05), .en(e0));
  mid m1(.io(w1), .v(8'h06), .en(e1));
  mid m2(.io(w1), .v(8'h07), .en(e2));

  initial begin
    #1 $display("m0 and m2 drive: nets %h %h leaves %h %h %h",
                w0, w1, m0.l.io, m1.l.io, m2.l.io);
    e0 = 1'b0;
    e1 = 1'b1;
    e2 = 1'b0;
    #1 $display("m1 drives: nets %h %h leaves %h %h %h",
                w0, w1, m0.l.io, m1.l.io, m2.l.io);
  end
endmodule
