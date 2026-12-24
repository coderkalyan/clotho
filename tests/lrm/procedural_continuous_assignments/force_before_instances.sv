// 23.6, 10.6.2: a force may name objects of an instance that appears later in the
// source. It hides changes of their drivers, and release returns each object to its
// driver.
module leaf (output logic [3:0] o, input logic [3:0] i);
  assign o = i;
endmodule

module mid;
  logic [3:0] a = 4'd5;
  logic [3:0] v;
  logic [3:0] p;
  wire [3:0] w;

  assign v = a;
  assign w = a;
  leaf l (.o(p), .i(a));
endmodule

module top;
  initial begin
    #1 force m.v = 4'd9;
    force m.w = 4'd9;
    force m.p = 4'd9;
    #1 m.a = 4'd6;
    #1 $display("forced: variable %0d, net %0d, port variable %0d", m.v, m.w, m.p);
    release m.v;
    release m.w;
    release m.p;
    #1 $display("released: variable %0d, net %0d, port variable %0d", m.v, m.w, m.p);
  end

  mid m ();
endmodule
